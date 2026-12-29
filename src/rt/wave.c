//
//  Copyright (C) 2013-2026  Nick Gasson
//
//  This program is free software: you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation, either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
//

#include "util.h"
#include "array.h"
#include "common.h"
#include "diag.h"
#include "fstapi.h"
#include "hash.h"
#include "jit/jit-layout.h"
#include "option.h"
#include "rt/defs.h"
#include "rt/model.h"
#include "rt/structs.h"
#include "rt/wave.h"
#include "rt/wave-live.h"
#include "printf.h"
#include "tree.h"
#include "type.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <unistd.h>
#include <limits.h>
#include <string.h>

#if !defined __CYGWIN__ && !defined __MINGW32__
#include <libgen.h>
#endif

#define USE_FST_ENUMS 0

typedef struct {
   char  *text;
   size_t len;
} glob_t;

typedef A(glob_t) glob_array_t;

typedef struct _fst_data fst_data_t;

typedef void (*fst_fmt_fn_t)(rt_watch_t *, fst_data_t *);
typedef void (*fst_part_fn_t)(fst_data_t *, int, const void *);

typedef struct {
   int64_t  mult;
   char    *name;
} fst_unit_t;

typedef struct {
   unsigned  count;
   unsigned  size;
   char     *strings;
} fst_enum_t;

typedef struct {
   unsigned  count;
   uint64_t *values;
   ident_t  *names;
} fst_names_t;

typedef struct {
   fst_fmt_fn_t                 fn;
   fst_part_fn_t                partfn;    // Only for Verilog types
   enum fstVarType              vartype;
   enum fstSupplementalDataType sdt;
   unsigned                     size;
   union {
      const char    *map;
      fst_unit_t    *units;
      fst_enum_t     literals;
      fst_names_t    names;
      fstEnumHandle  enumh;
   } u;
} fst_type_t;

// One variable of a Verilog object
typedef struct {
   fst_type_t *type;
   unsigned    offset;    // First element in this view of the signal
   unsigned    size;      // Number of elements
} fst_part_t;

typedef A(fst_part_t) part_array_t;

typedef struct _fst_data {
   wave_dumper_t *dumper;
   fst_type_t    *type;
   rt_watch_t    *watch;     // NULL if the signal is not recorded
   unsigned       nth;       // Index into the signals of the dumper
   tree_t         decl;
   rt_signal_t   *signal;
   uint8_t       *last;
   unsigned       size;
   unsigned       count;
   uint32_t       offset;    // First element of the signal
   uint32_t       width;     // Number of elements
   fst_part_t    *parts;     // Only for Verilog objects
   fst_data_t    *next;      // Other views of the same signal
   fstHandle      handle[];
} fst_data_t;

typedef A(fst_data_t *) data_array_t;

typedef struct {
   rt_signal_t *signal;
   fst_data_t  *data;      // NULL if there is no variable for this signal
   bool         logged;    // Selected with the log command
} wave_signal_t;

typedef A(wave_signal_t) wave_signals_t;
typedef A(fstHandle) handle_array_t;

typedef struct {
   int64_t      length;
   int64_t      msb;
   int64_t      lsb;
   range_kind_t dir;
} fst_dim_t;

typedef struct {
   FILE       *file;
   int         colour;
   text_buf_t *hier;
   bool        end_of_record;
} gtkw_writer_t;

typedef struct _wave_dumper {
   tree_t         top;
   void          *fst_ctx;
   lvw_t         *live;
   rt_model_t    *model;
   gtkw_writer_t *gtkw;
   FILE          *vcdfile;
   char          *tmpfst;
   uint64_t       last_time;
   jit_t         *jit;
   hash_t        *typecache;
   fst_type_t    *datatypes[DT_CHANDLE + 1];
   fst_type_t    *realbits;
   data_array_t   dumped;
   char          *file;
   wave_format_t  format;
   wave_signals_t signals;    // All signals of the model
   hash_t        *sigmap;     // Position in this array plus one
   data_array_t   stopping;   // Recorded until the end of the time step
   bool           lognone;    // Nothing is recorded unless logged
   bool           selected;   // The set of logged signals was changed
   bool           begun;      // Variables have been created
} wave_dumper_t;

// Calls an fstWriter function or its lvw_ equivalent depending on the
// output format
#define WV(wd, fn, ...) \
   ((wd)->live != NULL ? lvw_##fn((wd)->live, __VA_ARGS__) \
                       : fstWriter##fn((wd)->fst_ctx, __VA_ARGS__))
#define WV0(wd, fn) \
   ((wd)->live != NULL ? lvw_##fn((wd)->live) : fstWriter##fn((wd)->fst_ctx))

static glob_array_t incl;
static glob_array_t excl;

static void fst_process_signal(wave_dumper_t *wd, rt_scope_t *scope, tree_t d,
                               type_t type, text_buf_t *tb);
static bool wave_should_dump(rt_scope_t *scope, ident_t id);
static void wave_dumper_begin(wave_dumper_t *wd);
static void wave_stop_logging(wave_dumper_t *wd);

static bool should_dump_array(tree_t where, unsigned length)
{
   const unsigned limit = opt_get_int(OPT_DUMP_ARRAYS);
   if (limit > 0 && length <= limit)
      return true;

   static bool warned = false;
   if (warned || limit > 0)
      return false;

   if (tree_kind(where) == T_VERILOG) {
      notef("Verilog memories such as %s are not dumped by default, pass "
            "$bold$--dump-arrays$$ to include these in the waveform dump",
            istr(vlog_ident(tree_vlog(where))));
      warned = true;
      return false;
   }

   notef("arrays of composite types such as %pT are not dumped by default, "
         "pass $bold$--dump-arrays$$ to include these in the waveform dump",
         tree_type(where));

   warned = true;
   return false;
}

static void fst_close(rt_model_t *m, void *arg)
{
   wave_dumper_t *wd = arg;

   if (!wd->begun)
      wave_dumper_begin(wd);   // Nothing was simulated

   wave_stop_logging(wd);

   if (wd->live == NULL)
      fstWriterEmitTimeChange(wd->fst_ctx, model_now(m, NULL));
   else if (model_stop_time(m) != wd->last_time)
      lvw_EmitTimeChange(wd->live, model_stop_time(m));

   if (wd->live != NULL) {
      lvw_close(wd->live);
      wd->live  = NULL;
      wd->model = NULL;
      return;
   }

   fstWriterClose(wd->fst_ctx);

   if (wd->vcdfile) {
      if (wd->dumped.count == 0) {
         // The FST reader does not accept a file without variables
         fprintf(wd->vcdfile, "$version\n\t%s\n$end\n$timescale\n\t1fs\n"
                 "$end\n$enddefinitions $end\n#%"PRIu64"\n",
                 PACKAGE_STRING, model_now(m, NULL));
      }
      else {
         void *xc = fstReaderOpen(wd->tmpfst);
         if (xc == NULL)
            fatal("fstReaderOpen failed for temporary FST file");

         fstReaderSetVcdExtensions(xc, 1);
         if (!fstReaderProcessHier(xc, wd->vcdfile))
            fatal("fstReaderProcessHier failed");

         fstReaderSetFacProcessMaskAll(xc);
         fstReaderIterBlocks(xc, NULL, NULL, wd->vcdfile);

         fstReaderClose(xc);
      }

      fclose(wd->vcdfile);
      wd->vcdfile = NULL;

      if (unlink(wd->tmpfst) != 0)
         fatal_errno("unlink: %s", wd->tmpfst);

#if !defined __CYGWIN__ && !defined __MINGW32__
      char *tmpdir = dirname(wd->tmpfst);
      if (rmdir(tmpdir) != 0)
         fatal_errno("rmdir: %s", tmpdir);
#endif

      free(wd->tmpfst);
      wd->tmpfst = NULL;
   }

   wd->fst_ctx = NULL;
   wd->model   = NULL;
}

static void live_flush(rt_model_t *m, void *arg)
{
   wave_dumper_t *wd = arg;
   if (wd->live == NULL)
      return;

   // Tell the reader how far simulation time has advanced even if no
   // signal changed, then make everything so far visible
   const uint64_t now = model_stop_time(m);
   if (now != wd->last_time) {
      lvw_EmitTimeChange(wd->live, now);
      wd->last_time = now;
   }
   lvw_flush(wd->live);

   // Phase callbacks run once; the next `run` needs this again
   model_set_phase_cb(m, END_OF_SIMULATION, live_flush, wd);
}

static inline void fst_write_binary(uint64_t val, size_t size, char *buf)
{
   for (size_t j = 0; j < size; j++)
      buf[size - 1 - j] = (val & (UINT64_C(1) << j)) ? '1' : '0';
   buf[size] = '\0';
}

static const void *fst_value(const fst_data_t *data)
{
   return signal_value(data->signal) + data->offset * signal_size(data->signal);
}

static bool fst_changed(fst_data_t *data, size_t offset, size_t size)
{
   // Arrays with one FST variable per element and ports connected to a
   // part of a signal only write the values that differ from those
   // written last time
   if (data->last == NULL)
      return true;

   const uint8_t *value = fst_value(data);
   if (memcmp(data->last + offset, value + offset, size) == 0)
      return false;

   memcpy(data->last + offset, value + offset, size);
   return true;
}

static uint64_t fst_get_scalar(fst_data_t *data, int index)
{
   const void *p = fst_value(data);
   uint64_t val = 0;

#define FST_GET_SCALAR(type) val = ((const type *)p)[index]
   FOR_ALL_SIZES(signal_size(data->signal), FST_GET_SCALAR);
#undef FST_GET_SCALAR

   return val;
}

static void fst_fmt_int(rt_watch_t *w, fst_data_t *data)
{
   const size_t size = signal_size(data->signal);

   for (int i = 0; i < data->count; i++) {
      if (!fst_changed(data, i * size, size))
         continue;

      const uint64_t val = fst_get_scalar(data, i);

      char buf[data->type->size + 1];
      fst_write_binary(val, data->type->size, buf);

      WV(data->dumper, EmitValueChange, data->handle[i], buf);
   }
}

static void fst_fmt_real(rt_watch_t *w, fst_data_t *data)
{
   const size_t size = signal_size(data->signal);
   const uint8_t *p = fst_value(data);
   for (int i = 0; i < data->count; i++, p += size) {
      if (fst_changed(data, i * size, size))
         WV(data->dumper, EmitValueChange, data->handle[i], p);
   }
}

static void fst_fmt_physical(rt_watch_t *w, fst_data_t *data)
{
   const size_t size = signal_size(data->signal);

   for (int i = 0; i < data->count; i++) {
      if (!fst_changed(data, i * size, size))
         continue;

      const uint64_t val = fst_get_scalar(data, i);

      fst_unit_t *unit = data->type->u.units;
      while ((val % unit->mult) != 0)
         ++unit;

      char buf[128];
      checked_sprintf(buf, sizeof(buf), "%"PRIi64" %s",
                      val / unit->mult, unit->name);

      WV(data->dumper, EmitVariableLengthValueChange, data->handle[i],
         buf, strlen(buf));
   }
}

static void fst_fmt_chars(rt_watch_t *w, fst_data_t *data)
{
   const uint8_t *p = fst_value(data);
   for (int i = 0; i < data->count; i++, p += data->size) {
      if (!fst_changed(data, i * data->size, data->size))
         continue;
      else if (likely(data->type->u.map != NULL)) {
         char buf[data->size];
         for (int j = 0; j < data->size; j++)
            buf[j] = data->type->u.map[p[j]];
         WV(data->dumper, EmitValueChange, data->handle[i], buf);
      }
      else
         WV(data->dumper, EmitVariableLengthValueChange, data->handle[i],
            p, data->size);
   }
}

#if !USE_FST_ENUMS
static void fst_fmt_enum(rt_watch_t *w, fst_data_t *data)
{
   const size_t size = signal_size(data->signal);

   for (int i = 0; i < data->count; i++) {
      if (!fst_changed(data, i * size, size))
         continue;

      const uint64_t val = fst_get_scalar(data, i);

      fst_enum_t *e = &(data->type->u.literals);
      assert(val < e->count);

      const char *literal = e->strings + val * e->size;
      WV(data->dumper, EmitVariableLengthValueChange, data->handle[i],
                                             literal,
                                             strnlen(literal, e->size));
   }
}
#endif

static void fst_fmt_verilog(rt_watch_t *w, fst_data_t *data)
{
   const uint8_t *p = fst_value(data);
   for (int i = 0; i < data->count; i++, p += data->size) {
      if (!fst_changed(data, i * data->size, data->size))
         continue;

      char buf[data->size];
      for (int j = 0; j < data->size; j++)
         buf[j] = data->type->u.map[p[j] & 3];
      WV(data->dumper, EmitValueChange, data->handle[i], buf);
   }
}

static void fst_part_logic(fst_data_t *data, int nth, const void *value)
{
   const fst_part_t *part = &(data->parts[nth]);
   const uint8_t *p = value;

   char small[256], *buf = small;
   if (part->size > sizeof(small))
      buf = xmalloc(part->size);

   for (int i = 0; i < part->size; i++)
      buf[i] = part->type->u.map[p[i] & 3];

   WV(data->dumper, EmitValueChange, data->handle[nth], buf);

   if (buf != small)
      free(buf);
}

static void fst_part_real(fst_data_t *data, int nth, const void *value)
{
   WV(data->dumper, EmitValueChange, data->handle[nth], value);
}

static void fst_part_real_bits(fst_data_t *data, int nth, const void *value)
{
   // Real number in an array or structure

   const uint8_t *p = value;
   union { uint64_t bits; double real; } u = {};
   for (int i = 0; i < 64; i++)
      u.bits = (u.bits << 1) | (p[i] & 1);

   WV(data->dumper, EmitValueChange, data->handle[nth], &(u.real));
}

static void fst_part_enum(fst_data_t *data, int nth, const void *value)
{
   const fst_part_t *part = &(data->parts[nth]);
   const uint8_t *p = value;
   assert(part->size <= 64);

   char buf[80];
   const char *text = buf;
   size_t len;

   uint64_t bits = 0;
   bool defined = true, same = true;
   for (int i = 0; i < part->size; i++) {
      bits = (bits << 1) | (p[i] & 1);
      defined &= !(p[i] & 2);
      same &= (p[i] & 3) == (p[0] & 3);
   }

   if (defined) {
      const fst_names_t *names = &(part->type->u.names);
      int pos = 0;
      for (; pos < names->count && names->values[pos] != bits; pos++);

      if (pos < names->count) {
         text = istr(names->names[pos]);
         len = ident_len(names->names[pos]);
      }
      else   // Not one of the named values
         len = checked_sprintf(buf, sizeof(buf), "%u'd%"PRIu64,
                               part->size, bits);
   }
   else if (same) {
      buf[0] = "01zx"[p[0] & 3];
      len = 1;
   }
   else {
      len = checked_sprintf(buf, sizeof(buf), "%u'b", part->size);
      for (int i = 0; i < part->size; i++)
         buf[len++] = "01zx"[p[i] & 3];
   }

   WV(data->dumper, EmitVariableLengthValueChange, data->handle[nth],
      text, len);
}

static void fst_fmt_parts(fst_data_t *data)
{
   const size_t elemsz = signal_size(data->signal);
   const uint8_t *value = fst_value(data);

   for (int i = 0; i < data->count; i++) {
      const fst_part_t *part = &(data->parts[i]);
      const size_t offset = part->offset * elemsz;
      if (fst_changed(data, offset, part->size * elemsz))
         (*part->type->partfn)(data, i, value + offset);
   }
}

static void fst_emit_time(wave_dumper_t *wd, uint64_t now)
{
   if (now != wd->last_time) {
      WV(wd, EmitTimeChange, now);
      wd->last_time = now;
   }
}

static void fst_event_cb(uint64_t now, rt_signal_t *s, rt_watch_t *w,
                         void *user)
{
   fst_data_t *data = user;

   fst_emit_time(data->dumper, now);

   for (; data != NULL; data = data->next) {
      if (data->parts != NULL)
         fst_fmt_parts(data);
      else
         (*data->type->fn)(w, data);

      if (data->last == NULL
          && (data->count > 1 || data->width < signal_width(s))) {
         // Every element was written: from now on compare with this copy
         const size_t nbytes = data->width * signal_size(s);
         data->last = xmalloc(nbytes);
         memcpy(data->last, fst_value(data), nbytes);
      }
   }
}

static unsigned wave_add_signal(wave_dumper_t *wd, rt_signal_t *s)
{
   const wave_signal_t ws = {
      .signal = s,
      .logged = !wd->lognone,
   };
   APUSH(wd->signals, ws);
   hash_put(wd->sigmap, s, (void *)(uintptr_t)wd->signals.count);

   return wd->signals.count - 1;
}

static void wave_find_signals(wave_dumper_t *wd, rt_scope_t *scope)
{
   // The order is the same for each model of the design
   for (int i = 0; i < scope->signals.count; i++)
      wave_add_signal(wd, scope->signals.items[i]);

   for (int i = 0; i < scope->children.count; i++)
      wave_find_signals(wd, scope->children.items[i]);
}

static wave_signal_t *wave_get_signal(wave_dumper_t *wd, rt_signal_t *s)
{
   if (wd->sigmap == NULL)
      return NULL;

   const uintptr_t pos = (uintptr_t)hash_get(wd->sigmap, s);
   return pos > 0 ? &(wd->signals.items[pos - 1]) : NULL;
}

static fst_data_t *fst_get_data(wave_dumper_t *wd, rt_signal_t *s)
{
   wave_signal_t *ws = wave_get_signal(wd, s);
   return ws != NULL ? ws->data : NULL;
}

static void fst_add_data(wave_dumper_t *wd, fst_data_t *data)
{
   wave_signal_t *ws = wave_get_signal(wd, data->signal);
   assert(ws != NULL);
   assert(data->offset + data->width <= signal_width(data->signal));

   if (ws->data != NULL) {
      // Another view of a signal that is dumped already
      data->next     = ws->data->next;
      ws->data->next = data;
      return;
   }

   ws->data  = data;
   data->nth = ws - wd->signals.items;

   APUSH(wd->dumped, data);
}

static void fst_attach(wave_dumper_t *wd, fst_data_t *data)
{
   assert(data->watch == NULL);

   // Only the first view of the signal has a watch.  Every element is
   // written the next time.
   for (fst_data_t *it = data; it; it = it->next) {
      free(it->last);
      it->last = NULL;
   }

   data->watch = watch_new(wd->model, fst_event_cb, data, WATCH_POSTPONED, 1);
   model_set_event_cb(wd->model, data->signal, 0, signal_width(data->signal),
                      data->watch);
}

static void fst_detach(wave_dumper_t *wd, fst_data_t *data)
{
   watch_free(wd->model, data->watch);
   data->watch = NULL;
}

static int fst_compare_handle(const void *a, const void *b)
{
   const fstHandle ha = *(const fstHandle *)a, hb = *(const fstHandle *)b;
   return ha < hb ? -1 : ha > hb;
}

static void fst_emit_recording(wave_dumper_t *wd, const data_array_t *list,
                               bool on)
{
   // One record for each range of variables
   SCOPED_A(fstHandle) handles = AINIT;
   for (int i = 0; i < list->count; i++) {
      for (const fst_data_t *it = list->items[i]; it; it = it->next) {
         for (int j = 0; j < it->count; j++)
            APUSH(handles, it->handle[j]);
      }
   }

   if (handles.count == 0)
      return;

   qsort(handles.items, handles.count, sizeof(fstHandle), fst_compare_handle);

   for (int i = 0, first = 0; i < handles.count; i++) {
      if (i + 1 == handles.count
          || handles.items[i + 1] != handles.items[i] + 1) {
         lvw_EmitRecording(wd->live, handles.items[first], i + 1 - first, on);
         first = i + 1;
      }
   }
}

static fst_unit_t *fst_make_unit_map(type_t type)
{
   type_t base = type_base_recur(type);

   const int nunits = type_units(base);

   fst_unit_t *map = xmalloc(nunits * sizeof(fst_unit_t));
   for (int i = 0; i < nunits; i++) {
      tree_t unit = type_unit(base, nunits - 1 - i);
      map[i].mult = assume_int(tree_value(unit));
      map[i].name = strdup(istr(tree_ident(unit)));
   }

   return map;
}

static fst_type_t *fst_type_for(wave_dumper_t *wd, type_t type,
                                const loc_t *loc)
{
   if (is_anonymous_subtype(type)) {
      // Do not cache anonymous subtypes
      return fst_type_for(wd, type_base(type), loc);
   }

   fst_type_t *ft = hash_get(wd->typecache, type);
   if (ft == (void *)-1)
      return NULL;   // Failed for this type earlier
   else if (ft != NULL)
      return ft;

   ft = xcalloc(sizeof(fst_type_t));

   switch (type_kind(type)) {
   case T_SUBTYPE:
      {
         fst_type_t *baseft = fst_type_for(wd, type_base(type), loc);
         if (baseft == NULL)
            goto poison;

         *ft = *baseft;

         switch (is_well_known(type_ident(type))) {
         case W_STD_NATURAL:  ft->sdt = FST_SDT_VHDL_NATURAL; break;
         case W_STD_POSITIVE: ft->sdt = FST_SDT_VHDL_POSITIVE; break;
         case W_IEEE_LOGIC:   ft->sdt = FST_SDT_VHDL_STD_LOGIC; break;
         default: break;
         }
      }
      break;

   case T_INTEGER:
      {
         switch (is_well_known(type_ident(type))) {
         case W_VERILOG_NET_VALUE:
            ft->sdt     = FST_SDT_NONE;
            ft->vartype = FST_VT_SV_LOGIC;
            ft->fn      = fst_fmt_verilog;
            ft->u.map   = "01zx";
            ft->size    = 1;
            break;

         default:
            {
               int64_t low, high;
               range_bounds(range_of(type, 0), &low, &high);

               ft->vartype = FST_VT_VCD_INTEGER;
               ft->fn      = fst_fmt_int;
               ft->size    = bits_for_range(low, high);
               ft->sdt     = FST_SDT_VHDL_INTEGER;
            }
            break;
         }
      }
      break;

   case T_REAL:
      ft->vartype = FST_VT_VCD_REAL;
      ft->fn      = fst_fmt_real;
      ft->sdt     = FST_SDT_VHDL_REAL;
      break;

   case T_ENUM:
      {
         switch (is_well_known(type_ident(type))) {
         case W_IEEE_ULOGIC:
            ft->sdt     = FST_SDT_VHDL_STD_ULOGIC;
            ft->vartype = FST_VT_SV_LOGIC;
            ft->fn      = fst_fmt_chars;
            ft->u.map   = "UX01ZWLH-";
            ft->size    = 1;
            break;

         case W_STD_BIT:
            ft->sdt     = FST_SDT_VHDL_BIT;
            ft->vartype = FST_VT_SV_LOGIC;
            ft->fn      = fst_fmt_chars;
            ft->u.map   = "01";
            ft->size    = 1;
            break;

         case W_VERILOG_LOGIC:
            ft->sdt     = FST_SDT_NONE;
            ft->vartype = FST_VT_SV_LOGIC;
            ft->fn      = fst_fmt_verilog;
            ft->u.map   = "01zx";
            ft->size    = 1;
            break;

         case W_STD_CHAR: ft->sdt = FST_SDT_VHDL_CHARACTER; break;
         case W_STD_BOOL: ft->sdt = FST_SDT_VHDL_BOOLEAN; break;
         default:         ft->sdt = FST_SDT_NONE; break;
         }
      }

      if (ft->fn == NULL) {
         const int nlits = type_enum_literals(type);
         int maxsize = 0;
         for (int i = 0; i < nlits; i++) {
            ident_t id = tree_ident(type_enum_literal(type, i));
            maxsize = MAX(maxsize, ident_len(id) + 1);
         }

#if USE_FST_ENUMS
         const int nbits = bits_for_range(0, nlits - 1);
         char *lit_mem LOCAL = xmalloc((nbits + 1) * nlits);
         char *name_mem LOCAL = xmalloc_array(maxsize, nlits);
         const char **lits LOCAL = xmalloc_array(nlits, sizeof(char *));
         const char **names LOCAL = xmalloc_array(nlits, sizeof(char *));

         char *namep = name_mem;
         for (int i = 0; i < nlits; i++) {
            ident_t id = tree_ident(type_enum_literal(type, i));
            size_t len = ident_len(id) + 1;
            memcpy(namep, istr(id), len);
            names[i] = namep;
            namep += len;

            char *litp = lit_mem + i * (nbits + 1);
            fst_write_binary(i, nbits, litp);
            lits[i] = litp;
         }

         ft->vartype = FST_VT_SV_ENUM;
         ft->size    = nbits;
         ft->fn      = fst_fmt_int;

         ft->u.enumh = WV(wd, CreateEnumTable, type_pp(type),
                                                nlits, nbits, names, lits);
#else
         ft->vartype = FST_VT_GEN_STRING;
         ft->size    = 0;
         ft->fn      = fst_fmt_enum;

         ft->u.literals.count = nlits;
         ft->u.literals.size  = maxsize;

         ft->u.literals.strings = xmalloc(maxsize * nlits);
         for (int i = 0; i < nlits; i++) {
            char *p = ft->u.literals.strings + i*maxsize;
            strncpy(p, istr(tree_ident(type_enum_literal(type, i))), maxsize);
            for (; *p; p++)
               *p = tolower_iso88591(*p);
         }
#endif
      }
      break;

   case T_PHYSICAL:
      ft->sdt     = FST_SDT_NONE;
      ft->vartype = FST_VT_GEN_STRING;
      ft->size    = 0;
      ft->u.units = fst_make_unit_map(type);
      ft->fn      = fst_fmt_physical;
      break;

   case T_ARRAY:
      {
         if (dimension_of(type) > 1) {
            warn_at(loc, "cannot represent multidimensional arrays "
                    "in FST format");
            goto poison;
         }

         type_t elem = type_elem(type);
         fst_type_t *elemft = fst_type_for(wd, elem, loc);
         if (elemft == NULL) {
            warn_at(loc, "cannot represent arrays of array of type %s "
                    "in FST format", type_pp(elem));
            goto poison;
         }

         *ft = *elemft;

         switch (is_well_known(type_ident(type))) {
         case W_IEEE_ULOGIC_VECTOR:
            ft->sdt = FST_SDT_VHDL_STD_ULOGIC_VECTOR;
            break;
         case W_IEEE_LOGIC_VECTOR:
            ft->sdt = FST_SDT_VHDL_STD_LOGIC_VECTOR;
            break;
         case W_IEEE_SIGNED:
            ft->sdt = FST_SDT_VHDL_SIGNED;
            break;
         case W_IEEE_UNSIGNED:
            ft->sdt = FST_SDT_VHDL_UNSIGNED;
            break;
         case W_STD_STRING:
            ft->sdt     = FST_SDT_VHDL_STRING;
            ft->vartype = FST_VT_GEN_STRING;
            ft->fn      = fst_fmt_chars;
            ft->u.map   = NULL;
            ft->size    = 1;
            break;
         default:
            break;
         }
      }
      break;

   default:
      warn_at(loc, "cannot represent type %s in FST format", type_pp(type));
      goto poison;
   }

   hash_put(wd->typecache, type, ft);
   return ft;

 poison:
   hash_put(wd->typecache, type, (void *)-1);
   free(ft);
   return NULL;
}

static void *fst_get_ptr(wave_dumper_t *wd, rt_scope_t *scope, tree_t where)
{
   if (scope->kind == SCOPE_RECORD) {
      type_t rtype = type_elem_recur(tree_type(scope->where));
      assert(type_is_record(rtype));
      assert(type_field(rtype, tree_pos(where)) == where);

      const jit_layout_t *l = signal_layout_of(rtype);
      assert(l->nparts == type_fields(rtype));

      const ptrdiff_t offset = l->parts[tree_pos(where)].offset;

      return fst_get_ptr(wd, scope->parent, scope->where) + offset;
   }
   else if (scope->kind == SCOPE_ARRAY) {
      // Record nested inside array
      ffi_uarray_t *u = fst_get_ptr(wd, scope->parent, scope->where);
      return u->ptr;
   }
   else {
      assert(scope->kind == SCOPE_INSTANCE);
      jit_handle_t handle = jit_lazy_compile(wd->jit, scope->name);
      void *p = *mptr_get(scope->privdata);
      return jit_get_frame_var(wd->jit, handle, p, tree_ident(where));
   }
}

static void fst_get_array_range(wave_dumper_t *wd, type_t type,
                                rt_scope_t *scope, tree_t where, int dim,
                                int64_t *left, int64_t *right,
                                range_kind_t *dir, int64_t *length)
{
   if (!type_is_unconstrained(type)) {
      tree_t r = range_of(type, 0);
      if (folded_length(r, length)) {
         *dir = tree_subkind(r);
         *left = assume_int(tree_left(r));
         *right = assume_int(tree_right(r));
         return;
      }
   }

   const jit_layout_t *l = signal_layout_of(type);
   assert(l->parts[l->nparts - 1].class == LC_BOUNDS);

   void *base = fst_get_ptr(wd, scope, where);
   ffi_dim_t *dims = base + l->parts[l->nparts - 1].offset;

   *left   = dims[dim].left;
   *right  = ffi_array_right(dims[dim].left, dims[dim].length);
   *dir    = ffi_array_dir(dims[dim].length);
   *length = ffi_array_length(dims[dim].length);

   assert(*length >= 0 && *length < UINT32_MAX);
}

static enum fstVarDir fst_get_dir(rt_scope_t *scope, tree_t d)
{
   // Elements of a composite port have the mode of the port
   for (; scope != NULL && is_signal_scope(scope); scope = scope->parent)
      d = scope->where;

   if (tree_kind(d) != T_PORT_DECL)
      return FST_VD_IMPLICIT;

   switch (tree_subkind(d)) {
   case PORT_IN:      return FST_VD_INPUT;
   case PORT_OUT:     return FST_VD_OUTPUT;
   case PORT_INOUT:   return FST_VD_INOUT;
   case PORT_BUFFER:  return FST_VD_BUFFER;
   case PORT_LINKAGE: return FST_VD_LINKAGE;
   default:           return FST_VD_IMPLICIT;
   }
}

static fstHandle fst_create_handle(wave_dumper_t *wd, fst_data_t *data,
                                   const char *name, enum fstVarDir dir,
                                   type_t type, fstHandle alias)
{
   if (data->type->vartype == FST_VT_SV_ENUM)
      WV(wd, EmitEnumTableRef, data->type->u.enumh);

   return WV(wd, CreateVar2, data->type->vartype,
      dir,
      data->size,
      name,
      alias,
      type_pp(type),
      FST_SVT_VHDL_SIGNAL,
      data->type->sdt);
}

static const fst_data_t *fst_find_view(wave_dumper_t *wd,
                                       const fst_data_t *data)
{
   // Variables which have the same values as those of DATA because a port
   // is collapsed with the signal it is connected to

   for (const fst_data_t *it = fst_get_data(wd, data->signal); it;
        it = it->next) {
      if (it->offset != data->offset || it->width != data->width
          || it->count != data->count || it->size != data->size)
         continue;
      else if (it->parts != NULL) {
         // Declared in Verilog
         if (it->count == 1 && data->type->fn == fst_fmt_verilog
             && it->parts[0].type->partfn == fst_part_logic)
            return it;
      }
      else if (it->type->fn == data->type->fn
               && it->type->vartype == data->type->vartype
               && memcmp(&(it->type->u), &(data->type->u),
                         sizeof(data->type->u)) == 0)
         return it;
   }

   return NULL;
}

static void fst_finish_data(wave_dumper_t *wd, fst_data_t *data, bool alias)
{
   if (alias)
      free(data);   // The variables are written with those of another view
   else
      fst_add_data(wd, data);
}

static void fst_create_memory(wave_dumper_t *wd, fst_data_t *data,
                              const fst_data_t *view, int *pos,
                              const fst_dim_t *dims, int ndims, int curdim,
                              enum fstVarDir vd, type_t type, text_buf_t *tb)
{
   if (curdim == ndims - 1) {
      tb_printf(tb, "[%"PRIi64":%"PRIi64"]",
                dims[curdim].msb, dims[curdim].lsb);

      const fstHandle alias = view != NULL ? view->handle[*pos] : 0;
      data->handle[(*pos)++] = fst_create_handle(wd, data, tb_get(tb),
                                                 vd, type, alias);
   }
   else {
      const size_t pfxlen = tb_len(tb);
      type_t elem = type_elem(type);

      for (int i = 0; i < dims[curdim].length; i++) {
         tb_trim(tb, pfxlen);
         tb_printf(tb, "[%"PRIi64"]",
                   dims[curdim].msb + (dims[curdim].dir == RANGE_TO ? i : -i));
         fst_create_memory(wd, data, view, pos, dims, ndims, curdim + 1,
                           vd, elem, tb);
      }
   }
}

static void fst_create_array_var(wave_dumper_t *wd, tree_t d,
                                 rt_scope_t *scope, rt_signal_t *s,
                                 uint32_t offset, type_t type, text_buf_t *tb)
{
   const enum fstVarDir vd = fst_get_dir(scope, d);

   int64_t left, right, length;
   range_kind_t dir;
   fst_get_array_range(wd, type, scope, d, 0, &left, &right, &dir, &length);

   tb_rewind(tb);
   tb_istr(tb, tree_ident(d));
   tb_printf(tb, "[%"PRIi64":%"PRIi64"]", left, right);
   tb_downcase(tb);

   fst_data_t *data;
   const fst_data_t *view;

   type_t elem = type_elem(type);

   fst_type_t *ft = fst_type_for(wd, type, tree_loc(d));
   if (ft == NULL)
      return;

   if ((type_is_enum(elem) && ft->fn == fst_fmt_chars)
       || ft->fn == fst_fmt_verilog) {
      // Character-mapped enums like std_logic
      data = xcalloc(sizeof(fst_data_t) + sizeof(fstHandle));
      data->type  = ft;
      data->size  = length * ft->size;
      data->count = 1;

      data->signal = s;
      data->offset = offset;
      data->width  = length;

      view = fst_find_view(wd, data);

      data->handle[0] = fst_create_handle(wd, data, tb_get(tb), vd, type,
                                          view ? view->handle[0] : 0);

      if (wd->gtkw != NULL)
         fprintf(wd->gtkw->file, "%s.%s\n", tb_get(wd->gtkw->hier), tb_get(tb));
   }
   else if (!should_dump_array(d, length))
      return;   // Dumping memories and nested arrays can be slow
   else if (type_is_record(elem))
      return;   // Not yet supported
   else if (type_is_array(elem)) {
      SCOPED_A(fst_dim_t) dims = AINIT;

      fst_dim_t dim0 = { length, left, right, dir };
      APUSH(dims, dim0);

      int64_t e_length = 1;
      for (type_t e = elem; type_is_array(e); e = type_elem(e)) {
         if (dims.count > 1)
            length *= dims.items[dims.count - 1].length;

         fst_dim_t dim;
         assert(dimension_of(e) == 1);
         fst_get_array_range(wd, e, scope, d, dims.count,
                             &dim.msb, &dim.lsb, &dim.dir, &dim.length);

         APUSH(dims, dim);
         e_length = dim.length;
      }

      data = xcalloc_flex(sizeof(fst_data_t), length, sizeof(fstHandle));
      data->count = length;
      data->size  = e_length * ft->size;
      data->type  = ft;

      data->signal = s;
      data->offset = offset;
      data->width  = length * e_length;

      view = fst_find_view(wd, data);

      tb_rewind(tb);
      tb_istr(tb, tree_ident(d));
      tb_downcase(tb);

      int pos = 0;
      fst_create_memory(wd, data, view, &pos, dims.items, dims.count, 0,
                        vd, type, tb);
      assert(pos == length);

      WV0(wd, SetAttrEnd);
   }
   else {
      data = xcalloc_flex(sizeof(fst_data_t), length, sizeof(fstHandle));
      data->count = length;
      data->size  = ft->size;
      data->type  = ft;

      data->signal = s;
      data->offset = offset;
      data->width  = length;

      view = fst_find_view(wd, data);

      tb_rewind(tb);
      tb_istr(tb, tree_ident(d));
      tb_downcase(tb);

      const size_t pfxlen = tb_len(tb);

      for (int i = 0; i < length; i++) {
         tb_trim(tb, pfxlen);
         tb_printf(tb, "[%"PRIi64"]", dir == RANGE_TO ? left + i : left - i);

         data->handle[i] = fst_create_handle(wd, data, tb_get(tb), vd, elem,
                                             view ? view->handle[i] : 0);
      }

      WV0(wd, SetAttrEnd);
   }

   data->decl   = d;
   data->dumper = wd;

   fst_finish_data(wd, data, view != NULL);
}

static void fst_create_scalar_var(wave_dumper_t *wd, tree_t d,
                                  rt_scope_t *scope, rt_signal_t *s,
                                  uint32_t offset, type_t type, text_buf_t *tb)
{
   fst_type_t *ft = fst_type_for(wd, type, tree_loc(d));
   if (ft == NULL)
      return;

   fst_data_t *data = xcalloc(sizeof(fst_data_t) + sizeof(fstHandle));
   data->type   = ft;
   data->count  = 1;
   data->size   = ft->size;
   data->decl   = d;
   data->signal = s;
   data->offset = offset;
   data->width  = 1;
   data->dumper = wd;

   const fst_data_t *view = fst_find_view(wd, data);
   const enum fstVarDir dir = fst_get_dir(scope, d);

   tb_rewind(tb);
   tb_istr(tb, tree_ident(d));
   tb_downcase(tb);

   data->handle[0] = fst_create_handle(wd, data, tb_get(tb), dir, type,
                                       view ? view->handle[0] : 0);

   fst_finish_data(wd, data, view != NULL);

   if (wd->gtkw != NULL)
      fprintf(wd->gtkw->file, "%s.%s\n", tb_get(wd->gtkw->hier), tb_get(tb));
}

static void gtkw_print_scope_comment(gtkw_writer_t *gtkw, rt_scope_t *scope,
                                     rt_scope_kind_t kind, text_buf_t *tb,
                                     bool leaf)
{
   if (scope->parent != NULL && scope->parent->kind == kind) {
      gtkw_print_scope_comment(gtkw, scope->parent, kind, tb, false);
      fputc(kind == SCOPE_INSTANCE ? '/' : '.', gtkw->file);
   }
   else
      fputc('-', gtkw->file);

   if (scope->kind == SCOPE_INSTANCE && scope->parent->kind == SCOPE_ROOT) {
      // Do not emit the root scope label
   }
   else if (scope->kind == kind) {
      tb_rewind(tb);
      tb_istr(tb, tree_ident(scope->where));
      tb_downcase(tb);
      fputs(tb_get(tb), gtkw->file);
   }

   if (leaf)
      fprintf(gtkw->file, "%c\n", is_signal_scope(scope) ? ':' : '/');

   gtkw->end_of_record = false;
}

static void gtkw_start_of_signal(gtkw_writer_t *gtkw)
{
   if (gtkw == NULL)
      return;

   if (gtkw->end_of_record) {
      fputs("-\n", gtkw->file);  // Blank line after record
      gtkw->end_of_record = false;
   }

   fprintf(gtkw->file, "[color] %d\n", gtkw->colour);
}

static void gtkw_end_of_signal(gtkw_writer_t *gtkw, const char *name)
{
   if (gtkw == NULL)
      return;

   fprintf(gtkw->file, "%s.%s\n", tb_get(gtkw->hier), name);
}

static void fst_create_record_var(wave_dumper_t *wd, tree_t d,
                                  rt_scope_t *scope, type_t type,
                                  const char *suffix, text_buf_t *tb)
{
   tb_rewind(tb);
   tb_istr(tb, tree_ident(d));
   tb_cat(tb, suffix);
   tb_downcase(tb);

   WV(wd, SetScope, FST_ST_VHDL_RECORD, tb_get(tb), NULL);

   size_t hlen = 0;
   if (wd->gtkw != NULL) {
      hlen = tb_len(wd->gtkw->hier);
      tb_printf(wd->gtkw->hier, ".%s", tb_get(tb));
      gtkw_print_scope_comment(wd->gtkw, scope, scope->kind, tb, true);
   }

   const int nfields = type_fields(type);
   for (int i = 0; i < nfields; i++) {
      tree_t f = type_field(type, i);
      tree_t cons = type_constraint_for_field(type, f);
      fst_process_signal(wd, scope, f, tree_type(cons ?: f), tb);
   }

   WV0(wd, SetUpscope);

   if (wd->gtkw != NULL) {
      tb_trim(wd->gtkw->hier, hlen);
      wd->gtkw->end_of_record = true;
   }
}

static void fst_create_record_array_var(wave_dumper_t *wd, tree_t d,
                                        rt_scope_t *scope, type_t type,
                                        int dim, int start, int count,
                                        const char *prefix, text_buf_t *tb)
{
   if (dimension_of(type) > 1)
      return;   // Not supported

   int64_t left, right, length;
   range_kind_t dir;
   fst_get_array_range(wd, type, scope->parent, d, dim, &left, &right,
                       &dir, &length);

   if (length == 0)
      return;

   type_t elem = type_elem(type);
   const bool nested = type_is_array(elem);

   assert(count % length == 0);
   const int stride = count / length;

   for (int i = start, index = 0; i < start + count; i += stride, index++) {
      rt_scope_t *sub = AGET(scope->children, i);

      char suffix[64];
      checked_sprintf(suffix, sizeof(suffix), "%s[%"PRIi64"]", prefix,
                      dir == RANGE_TO ? left + index : left - index);

      if (nested)
         fst_create_record_array_var(wd, d, scope, elem, dim + 1, i,
                                     stride, suffix, tb);
      else
         fst_create_record_var(wd, d, sub, elem, suffix, tb);
   }
}

static bool wave_in_file(wave_dumper_t *wd, rt_signal_t *s)
{
   // A live stream has a variable for every signal so it can be logged
   // later, other files only for those which are logged
   wave_signal_t *ws = wave_get_signal(wd, s);
   if (ws == NULL)
      ws = &(wd->signals.items[wave_add_signal(wd, s)]);

   return wd->live != NULL || ws->logged;
}

static void fst_process_signal(wave_dumper_t *wd, rt_scope_t *scope, tree_t d,
                               type_t type, text_buf_t *tb)
{
   if (type_is_homogeneous(type)) {
      gtkw_start_of_signal(wd->gtkw);

      uint32_t offset;
      rt_signal_t *s = find_signal(scope, d, &offset);
      if (s == NULL || !wave_in_file(wd, s))
         return;
      else if (type_is_array(type))
         fst_create_array_var(wd, d, scope, s, offset, type, tb);
      else
         fst_create_scalar_var(wd, d, scope, s, offset, type, tb);
   }
   else if (type_is_record(type)) {
      rt_scope_t *sub = child_scope(scope, d);
      if (sub != NULL)   // NULL means signal was optimised out
         fst_create_record_var(wd, d, sub, type, "", tb);
   }
   else {
      rt_scope_t *sub = child_scope(scope, d);
      if (sub != NULL && should_dump_array(d, sub->children.count))
         fst_create_record_array_var(wd, d, sub, type, 0, 0,
                                     sub->children.count, "", tb);
   }
}

static fst_type_t *fst_get_data_type(wave_dumper_t *wd, data_type_t dt)
{
   if (wd->datatypes[dt] == (void *)-1)
      return NULL;
   else if (wd->datatypes[dt] != NULL)
      return wd->datatypes[dt];

   fst_type_t *ft = xcalloc(sizeof(fst_type_t));
   ft->sdt    = FST_SDT_NONE;
   ft->partfn = fst_part_logic;
   ft->u.map  = "01zx";
   ft->size   = 1;

   switch (dt) {
   case DT_LOGIC:
   case DT_IMPLICIT:
      ft->vartype = FST_VT_SV_LOGIC;
      break;
   case DT_INTEGER:
      ft->vartype = FST_VT_VCD_INTEGER;
      break;
   case DT_BIT:
      ft->vartype = FST_VT_SV_BIT;
      break;
   case DT_BYTE:
      ft->vartype = FST_VT_SV_BYTE;
      break;
   case DT_SHORTINT:
      ft->vartype = FST_VT_SV_SHORTINT;
      break;
   case DT_INT:
      ft->vartype = FST_VT_SV_INT;
      break;
   case DT_LONGINT:
      ft->vartype = FST_VT_SV_LONGINT;
      break;
   case DT_TIME:
      ft->vartype = FST_VT_VCD_TIME;
      break;
   case DT_REAL:
   case DT_REALTIME:
   case DT_SHORTREAL:   // Also stored in double precision
      ft->vartype = FST_VT_VCD_REAL;
      ft->partfn  = fst_part_real;
      ft->size    = 0;
      break;
   default:
      goto poison;
   }

   return (wd->datatypes[dt] = ft);

 poison:
   wd->datatypes[dt] = (void *)-1;
   free(ft);
   return NULL;
}

static fst_type_t *fst_get_real_bits(wave_dumper_t *wd)
{
   if (wd->realbits == NULL) {
      fst_type_t *ft = xcalloc(sizeof(fst_type_t));
      ft->sdt     = FST_SDT_NONE;
      ft->vartype = FST_VT_VCD_REAL;
      ft->partfn  = fst_part_real_bits;
      ft->size    = 0;
      wd->realbits = ft;
   }

   return wd->realbits;
}

static fst_type_t *fst_get_enum_type(wave_dumper_t *wd, vlog_node_t v)
{
   fst_type_t *ft = hash_get(wd->typecache, v);
   if (ft != NULL)
      return ft;

   const int ndecls = vlog_decls(v);
   const unsigned size = vlog_size(v);

   uint64_t *values LOCAL = xmalloc_array(ndecls, sizeof(uint64_t));
   const uint64_t mask = size < 64 ? (UINT64_C(1) << size) - 1 : UINT64_MAX;

   bool known = size <= 64;
   for (int i = 0; i < ndecls && known; i++) {
      int64_t value;
      known = vlog_get_const(vlog_decl(v, i), &value);
      values[i] = value & mask;
   }

   if (known) {
      ft = xcalloc(sizeof(fst_type_t));
      ft->sdt     = FST_SDT_NONE;
      ft->vartype = FST_VT_GEN_STRING;
      ft->partfn  = fst_part_enum;
      ft->size    = 0;

      ft->u.names.count  = ndecls;
      ft->u.names.names  = xmalloc_array(ndecls, sizeof(ident_t));
      ft->u.names.values = values;
      values = NULL;

      for (int i = 0; i < ndecls; i++)
         ft->u.names.names[i] = vlog_ident(vlog_decl(v, i));
   }
   else
      ft = fst_get_data_type(wd, DT_LOGIC);

   hash_put(wd->typecache, v, ft);
   return ft;
}

typedef struct {
   wave_dumper_t    *wd;
   tree_t            where;
   fst_data_t       *data;      // NULL if only collecting the parts
   const fst_data_t *primary;   // Variables are aliases of these
   part_array_t      parts;
   unsigned          pos;
   bool              scalar;    // Real number which is not part of a vector
   enum fstVarDir    dir;
   text_buf_t       *tb;
   gtkw_writer_t    *gtkw;
} fst_vlog_t;

static void fst_verilog_part(fst_vlog_t *ctx, fst_type_t *ft, unsigned offset,
                             unsigned size)
{
   if (ft == NULL)
      return;   // Not supported

   if (ctx->data == NULL && ctx->primary == NULL) {
      fst_part_t part = { .type = ft, .offset = offset, .size = size };
      APUSH(ctx->parts, part);
      return;
   }

   const int nth = ctx->pos++;
   const fstHandle alias =
      ctx->primary != NULL ? ctx->primary->handle[nth] : 0;

   wave_dumper_t *wd = ctx->wd;
   fstHandle handle = WV(wd, CreateVar2, ft->vartype, ctx->dir,
                         size * ft->size, tb_get(ctx->tb), alias, NULL,
                         FST_SVT_NONE, ft->sdt);

   if (ctx->data != NULL)
      ctx->data->handle[nth] = handle;

   gtkw_end_of_signal(ctx->gtkw, tb_get(ctx->tb));
}

static void fst_verilog_value(fst_vlog_t *ctx, vlog_node_t v, int dim,
                              unsigned offset)
{
   // Create the variables for a value of type V with the name in the text
   // buffer, which is overwritten.  The first DIM ranges have an index in
   // the name already.

   wave_dumper_t *wd = ctx->wd;
   text_buf_t *tb = ctx->tb;

   vlog_node_t type = vlog_get_type(v);
   switch (vlog_kind(type)) {
   case V_ENUM_DECL:
      fst_verilog_part(ctx, fst_get_enum_type(wd, type), offset,
                       vlog_size(type));
      break;

   case V_STRUCT_DECL:
   case V_UNION_DECL:
      if (vlog_flags(type) & VLOG_F_PACKED) {
         const unsigned size = vlog_size(type);
         tb_printf(tb, "[%u:0]", size - 1);
         fst_verilog_part(ctx, fst_get_data_type(wd, DT_LOGIC), offset, size);
      }
      else if (vlog_kind(type) == V_STRUCT_DECL) {
         const bool create = ctx->data != NULL || ctx->primary != NULL;
         size_t hlen = 0;

         if (create)
            WV(wd, SetScope, FST_ST_VCD_STRUCT, tb_get(tb), NULL);

         if (ctx->gtkw != NULL) {
            hlen = tb_len(ctx->gtkw->hier);
            tb_printf(ctx->gtkw->hier, ".%s", tb_get(tb));
         }

         const int ndecls = vlog_decls(type);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(type, i);
            tb_rewind(tb);
            tb_istr(tb, vlog_ident(d));
            fst_verilog_value(ctx, vlog_type(d), 0, offset);
            offset += vlog_size(vlog_type(d));
         }

         if (ctx->gtkw != NULL)
            tb_trim(ctx->gtkw->hier, hlen);

         if (create)
            WV0(wd, SetUpscope);
      }
      break;

   case V_DATA_TYPE:
      {
         const int nranges = vlog_ranges(type);

         unsigned size = vlog_size(type);
         for (int i = 0; i < dim; i++)
            size /= MAX(1, vlog_size(vlog_range(type, i)));

         if (dim < nranges
             && vlog_subkind(vlog_range(type, dim)) == V_DIM_UNPACKED) {
            // Member of a structure which is an array
            vlog_node_t r = vlog_range(type, dim);
            const unsigned length = vlog_size(r);
            if (!should_dump_array(ctx->where, length))
               return;

            int64_t left, right;
            vlog_bounds(r, &left, &right);

            char *prefix LOCAL = xstrdup(tb_get(tb));
            for (unsigned i = 0; i < length; i++) {
               tb_rewind(tb);
               tb_printf(tb, "%s[%"PRIi64"]", prefix,
                         left < right ? left + i : left - i);
               fst_verilog_value(ctx, type, dim + 1,
                                 offset + i * (size / length));
            }
         }
         else if (vlog_has_type(type) && dim == nranges)
            fst_verilog_value(ctx, vlog_type(type), 0, offset);
         else if (vlog_has_type(type) || nranges - dim > 1) {
            // More than one packed dimension
            const data_type_t dt =
               vlog_has_type(type) ? DT_LOGIC : vlog_subkind(type);
            tb_printf(tb, "[%u:0]", size - 1);
            fst_verilog_part(ctx, fst_get_data_type(wd, dt), offset, size);
         }
         else {
            const data_type_t dt = vlog_subkind(type);
            if (dim < nranges
                && (dt == DT_LOGIC || dt == DT_IMPLICIT || dt == DT_BIT)) {
               int64_t left, right;
               vlog_bounds(vlog_range(type, dim), &left, &right);
               tb_printf(tb, "[%"PRIi64":%"PRIi64"]", left, right);
            }

            if ((dt == DT_REAL || dt == DT_SHORTREAL) && !ctx->scalar)
               fst_verilog_part(ctx, fst_get_real_bits(wd), offset, 64);
            else
               fst_verilog_part(ctx, fst_get_data_type(wd, dt), offset,
                                ctx->scalar ? 1 : size);
         }
      }
      break;

   default:
      break;   // Not supported
   }
}

static void fst_verilog_words(fst_vlog_t *ctx, vlog_node_t v, int dim,
                              unsigned offset, unsigned stride)
{
   // Memories have one variable per word named like m[3][7:0]

   if (dim == vlog_ranges(v)) {
      fst_verilog_value(ctx, vlog_type(v), 0, offset);
      return;
   }

   // Words are stored in index order starting from the left bound
   vlog_node_t r = vlog_range(v, dim);
   int64_t left, right;
   vlog_bounds(r, &left, &right);

   char *prefix LOCAL = xstrdup(tb_get(ctx->tb));
   const unsigned length = vlog_size(r);
   for (unsigned i = 0; i < length; i++) {
      tb_rewind(ctx->tb);
      tb_printf(ctx->tb, "%s[%"PRIi64"]", prefix,
                left < right ? left + i : left - i);
      fst_verilog_words(ctx, v, dim + 1, offset + i * (stride / length),
                        stride / length);
   }
}

static bool fst_can_alias(const fst_data_t *primary, const part_array_t *parts,
                          uint32_t offset, uint32_t width)
{
   // True if the variables would have the same values as those of the
   // signal that was dumped first

   if (primary->offset != offset || primary->width != width)
      return false;
   else if (primary->count != parts->count)
      return false;
   else if (primary->parts == NULL) {
      // The primary signal was declared in VHDL
      const fst_part_t *p = &(parts->items[0]);
      return p->type->vartype != FST_VT_GEN_STRING
         && primary->size == p->size * p->type->size
         && (primary->type->vartype == p->type->vartype
             || (primary->type->vartype == FST_VT_SV_LOGIC
                 && p->type->partfn == fst_part_logic));
   }

   for (int i = 0; i < parts->count; i++) {
      const fst_part_t *a = &(primary->parts[i]), *b = &(parts->items[i]);
      if (a->offset != b->offset || a->size != b->size
          || a->type->partfn != b->type->partfn
          || (a->type != b->type && a->type->partfn == fst_part_enum))
         return false;
   }

   return true;
}

static bool fst_is_verilog_signal(rt_signal_t *s)
{
   // The ports of a module instantiated from VHDL are declared with the
   // types in the package NVC.VERILOG

   if (tree_kind(s->where) == T_VERILOG)
      return true;

   type_t base = type_base_recur(type_elem_recur(tree_type(s->where)));
   switch (is_well_known(type_ident(base))) {
   case W_VERILOG_LOGIC:
   case W_VERILOG_NET_VALUE:
      return true;
   default:
      return false;
   }
}

static void fst_process_verilog(wave_dumper_t *wd, rt_scope_t *scope,
                                tree_t wrap, vlog_node_t v, text_buf_t *tb)
{
   gtkw_start_of_signal(wd->gtkw);

   uint32_t offset;
   rt_signal_t *s = find_signal(scope, wrap, &offset);
   if (s == NULL || !wave_in_file(wd, s))
      return;

   const int nunpacked = vlog_ranges(v);
   const unsigned words = vlog_size(v);
   if (nunpacked > 0 && !should_dump_array(wrap, words))
      return;

   // Ports of a Verilog module are translated to VHDL port declarations
   // with the same name as the net or variable
   enum fstVarDir dir = FST_VD_IMPLICIT;
   const int nports = tree_ports(scope->where);
   for (int i = 0; i < nports; i++) {
      tree_t p = tree_port(scope->where, i);
      if (tree_ident(p) == vlog_ident(v)) {
         dir = fst_get_dir(scope, p);
         break;
      }
   }

   fst_vlog_t ctx = { .wd = wd, .where = wrap, .dir = dir, .tb = tb };

   unsigned width = signal_width(s);
   ctx.scalar = signal_size(s) == sizeof(double);

   if (s->where != wrap) {
      // The port may be connected to a part of the signal
      const unsigned size = ctx.scalar ? words : vlog_width(v) * words;
      assert(offset + size <= width);
      width = size;
   }

   tb_rewind(tb);
   tb_istr(tb, vlog_ident(v));
   fst_verilog_words(&ctx, v, 0, 0, width);

   if (ctx.parts.count == 0)
      return;   // Not supported

   if (s->where != wrap) {
      // A port collapsed into the net it is connected to: an alias of the
      // variables of that net if they have the same types
      for (const fst_data_t *it = fst_get_data(wd, s); it; it = it->next) {
         if (fst_can_alias(it, &ctx.parts, offset, width)) {
            ctx.primary = it;
            break;
         }
      }

      if (ctx.primary == NULL && !fst_is_verilog_signal(s)) {
         ACLEAR(ctx.parts);
         return;   // Values are stored in another way
      }
   }

   fst_data_t *data = NULL;
   if (ctx.primary == NULL) {
      const fst_part_t *first = &(ctx.parts.items[0]);
      assert(ctx.parts.items[ctx.parts.count - 1].offset
             + ctx.parts.items[ctx.parts.count - 1].size <= width);

      data = xcalloc_flex(sizeof(fst_data_t), ctx.parts.count,
                          sizeof(fstHandle));
      data->type   = first->type;
      data->count  = ctx.parts.count;
      data->size   = first->size * first->type->size;
      data->offset = offset;
      data->width  = width;
      data->parts  = ctx.parts.items;
      data->decl   = wrap;
      data->signal = s;
      data->dumper = wd;

      ctx.data = data;
   }

   if (nunpacked == 0)
      ctx.gtkw = wd->gtkw;

   tb_rewind(tb);
   tb_istr(tb, vlog_ident(v));
   fst_verilog_words(&ctx, v, 0, 0, width);
   assert(ctx.pos == ctx.parts.count);

   if (data == NULL)
      ACLEAR(ctx.parts);
   else
      fst_add_data(wd, data);
}

static hset_t *fst_ambiguous_names(tree_t block)
{
   // Instances in Verilog may have names that only differ in case
   const int nstmts = tree_stmts(block);
   if (nstmts < 2)
      return NULL;

   hash_t *map = hash_new(nstmts * 2);
   hset_t *result = NULL;

   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(block, i);
      if (tree_kind(s) != T_BLOCK)
         continue;

      ident_t name = tree_ident(s), lower = ident_downcase(name);
      ident_t exist = hash_get(map, lower);
      if (exist == NULL)
         hash_put(map, lower, name);
      else if (exist != name) {
         if (result == NULL)
            result = hset_new(16);

         hset_insert(result, exist);
         hset_insert(result, name);
      }
   }

   hash_free(map);
   return result;
}

static void fst_enter_scope(wave_dumper_t *wd, tree_t unit, rt_scope_t *scope,
                            hset_t *ambiguous, text_buf_t *tb)
{
   enum fstScopeType st;
   switch (tree_kind(unit)) {
   case T_ARCH: st = FST_ST_VHDL_ARCHITECTURE; break;
   case T_BLOCK: st = FST_ST_VHDL_BLOCK; break;
   case T_FOR_GENERATE: st = FST_ST_VHDL_FOR_GENERATE; break;
   case T_IF_GENERATE: st = FST_ST_VHDL_IF_GENERATE; break;
   case T_PACKAGE: st = FST_ST_VHDL_PACKAGE; break;
   case T_COMPONENT: st = FST_ST_VHDL_ARCHITECTURE; break;
   case T_VERILOG: st = FST_ST_VCD_MODULE; break;
   default:
      st = FST_ST_VHDL_ARCHITECTURE;
      warn_at(tree_loc(unit), "no FST scope type for %s",
              tree_kind_str(tree_kind(unit)));
      break;
   }

   const loc_t *loc = tree_loc(unit);
   WV(wd, SetSourceStem, loc_file_str(loc), loc->first_line, 1);

   tb_rewind(tb);
   tb_istr(tb, tree_ident(scope->where));
   if (ambiguous == NULL
       || !hset_contains(ambiguous, tree_ident(scope->where)))
      tb_downcase(tb);

   // TODO: store the component name in T_HIER somehow?
   WV(wd, SetScope, st, tb_get(tb), "");

   if (wd->gtkw != NULL) {
      if (scope->kind == SCOPE_INSTANCE && tb_len(wd->gtkw->hier) > 0)
         tb_append(wd->gtkw->hier, '.');
      tb_cat(wd->gtkw->hier, tb_get(tb));

      gtkw_print_scope_comment(wd->gtkw, scope, scope->kind, tb, true);

      wd->gtkw->colour = (wd->gtkw->colour % 7) + 1;
   }
}

static void fst_leave_scope(wave_dumper_t *wd)
{
   WV0(wd, SetUpscope);

   if (wd->gtkw != NULL) {
      const char *h = tb_get(wd->gtkw->hier);
      const char *prev = strrchr(h, '.');
      if (prev != NULL)
         tb_trim(wd->gtkw->hier, prev - h);
   }
}

static void fst_walk_design(wave_dumper_t *wd, tree_t block,
                            hset_t *ambiguous)
{
   tree_t h = tree_decl(block, 0);
   assert(tree_kind(h) == T_HIER);

   rt_scope_t *scope = find_scope(wd->model, block);
   if (scope == NULL)
      fatal_trace("missing scope for %s", istr(tree_ident(block)));

   LOCAL_TEXT_BUF tb = tb_new();
   fst_enter_scope(wd, tree_ref(h), scope, ambiguous, tb);

   if (tree_subkind(h) == T_COMPONENT && tree_stmts(block) > 0) {
      // Skip over implicit block statement created for component
      // instantiation
      block = tree_stmt(block, 0);
      assert(tree_kind(block) == T_BLOCK);

      scope = find_scope(wd->model, block);
   }

   const int nports = tree_ports(block);
   for (int i = 0; i < nports; i++) {
      tree_t p = tree_port(block, i);
      if (wave_should_dump(scope, tree_ident(p)))
         fst_process_signal(wd, scope, p, tree_type(p), tb);
   }

   const int ndecls = tree_decls(block);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(block, i);
      switch (tree_kind(d)) {
      case T_SIGNAL_DECL:
         if (wave_should_dump(scope, tree_ident(d)))
            fst_process_signal(wd, scope, d, tree_type(d), tb);
         break;
      case T_VERILOG:
         {
            vlog_node_t v = tree_vlog(d);
            const vlog_kind_t kind = vlog_kind(v);
            if (kind != V_NET_DECL && kind != V_VAR_DECL)
               continue;
            else if (wave_should_dump(scope, vlog_ident(v)))
               fst_process_verilog(wd, scope, d, v, tb);
         }
         break;
      default:
         break;
      }
   }

   hset_t *names = fst_ambiguous_names(block);

   const int nstmts = tree_stmts(block);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(block, i);
      switch (tree_kind(s)) {
      case T_BLOCK:
         fst_walk_design(wd, s, names);
         break;
      case T_PROCESS:
      case T_VERILOG:
         break;
      case T_PSL_DIRECT:
         break;   // TODO: consider emitting to FST
      default:
         fatal_trace("cannot handle tree kind %s in fst_walk_design",
                     tree_kind_str(tree_kind(s)));
      }
   }

   if (names != NULL)
      hset_free(names);

   fst_leave_scope(wd);
}

static void fst_walk_packages(wave_dumper_t *wd)
{
   rt_scope_t *root = root_scope(wd->model);
   assert(root != NULL);
   assert(root->kind == SCOPE_ROOT);

   if (wd->gtkw != NULL)
      tb_rewind(wd->gtkw->hier);

   LOCAL_TEXT_BUF tb = tb_new();

   for (int i = 0; i < root->children.count; i++) {
      rt_scope_t *s = root->children.items[i];
      if (s->kind != SCOPE_PACKAGE)
         continue;

      fst_enter_scope(wd, s->where, s, NULL, tb);

      const int ndecls = tree_decls(s->where);
      for (int j = 0; j < ndecls; j++) {
         tree_t d = tree_decl(s->where, j);
         if (tree_kind(d) == T_SIGNAL_DECL)
            fst_process_signal(wd, s, d, tree_type(d), tb);
      }

      fst_leave_scope(wd);
   }
}

static void wave_dumper_bind(wave_dumper_t *wd, rt_model_t *m, jit_t *jit)
{
   assert(wd->sigmap == NULL);

   wd->last_time = UINT64_MAX;
   wd->model     = m;
   wd->jit       = jit;
   wd->begun     = false;
   wd->sigmap    = hash_new(256);

   wave_find_signals(wd, root_scope(m));
}

static void wave_dumper_unbind(wave_dumper_t *wd)
{
   if (wd->sigmap != NULL)
      hash_free(wd->sigmap);
   wd->sigmap = NULL;

   ACLEAR(wd->signals);
   ACLEAR(wd->stopping);
}

static void wave_dumper_begin(wave_dumper_t *wd)
{
   wd->begun = true;

   const int nroots = tree_stmts(wd->top);
   for (int i = 0; i < nroots; i++)
      fst_walk_design(wd, tree_stmt(wd->top, i), NULL);

   fst_walk_packages(wd);

   if (wd->gtkw != NULL) {
      fclose(wd->gtkw->file);
      tb_free(wd->gtkw->hier);
      free(wd->gtkw);
      wd->gtkw = NULL;
   }

   data_array_t off = AINIT;
   for (int i = 0; i < wd->dumped.count; i++) {
      fst_data_t *data = wd->dumped.items[i];
      if (wd->signals.items[data->nth].logged)
         fst_attach(wd, data);
      else
         APUSH(off, data);
   }

   if (off.count > 0) {
      // Comes before the first time so nothing was recorded from the start
      fst_emit_recording(wd, &off, false);
      ACLEAR(off);
   }

   // Emitting the initial values must happen after all FST variables
   // are created to avoid expensive mmap/munmap calls
   for (int i = 0; i < wd->dumped.count; i++) {
      fst_data_t *data = wd->dumped.items[i];
      if (data->watch != NULL)
         fst_event_cb(0, data->signal, data->watch, data);
   }

   if (wd->live != NULL)
      lvw_flush(wd->live);
}

static void wave_begin_cb(rt_model_t *m, void *arg)
{
   wave_dumper_t *wd = arg;
   if (wd->model == m && !wd->begun)
      wave_dumper_begin(wd);
}

void wave_dumper_restart(wave_dumper_t *wd, rt_model_t *m, jit_t *jit)
{
   wave_dumper_bind(wd, m, jit);
   wave_dumper_begin(wd);
   model_set_phase_cb(m, END_OF_SIMULATION, fst_close, wd);
}

static void wave_dumper_begin_shell(wave_dumper_t *wd)
{
   // The TCL shell may call model_run many times, each of which runs the
   // end of simulation callbacks, so the file is closed explicitly by
   // wave_dumper_finish when the shell exits instead
   if (wd->live != NULL) {
      wave_dumper_begin(wd);
      model_set_phase_cb(wd->model, END_OF_SIMULATION, live_flush, wd);
   }
   else {
      // The variables in the file are the signals logged before the
      // simulation starts
      model_set_phase_cb(wd->model, START_OF_SIMULATION, wave_begin_cb, wd);
   }
}

void wave_dumper_start_shell(wave_dumper_t *wd, rt_model_t *m, jit_t *jit)
{
   wave_dumper_bind(wd, m, jit);
   wave_dumper_begin_shell(wd);
}

static void wave_stop_logging(wave_dumper_t *wd)
{
   // Called at the end of a time step for signals which are not logged any
   // longer, so the values at this time are complete

   data_array_t off = AINIT;
   for (int i = 0; i < wd->stopping.count; i++) {
      fst_data_t *data = wd->stopping.items[i];
      if (data->watch != NULL && !wd->signals.items[data->nth].logged) {
         fst_detach(wd, data);
         APUSH(off, data);
      }
   }

   ARESIZE(wd->stopping, 0);

   if (off.count > 0) {
      fst_emit_time(wd, model_stop_time(wd->model));
      fst_emit_recording(wd, &off, false);
      ACLEAR(off);
   }
}

static void wave_stop_logging_cb(rt_model_t *m, void *arg)
{
   wave_dumper_t *wd = arg;
   if (wd->model == m)
      wave_stop_logging(wd);
}

void wave_dumper_log_none(wave_dumper_t *wd)
{
   assert(wd->sigmap == NULL);
   wd->lognone  = true;
   wd->selected = true;
}

bool wave_dumper_log(wave_dumper_t *wd, rt_signal_t *const *signals,
                     unsigned count, bool on)
{
   // Start or stop recording signals at the present time.  Returns false
   // if this is not possible because the variables of an FST or VCD file
   // cannot change once the simulation has started.

   if (wd->model == NULL)
      return true;   // Closed already
   else if (wd->live == NULL) {
      if (!wd->begun && on && !wd->selected && count > 0) {
         // Everything was recorded only because nothing was selected
         for (int i = 0; i < wd->signals.count; i++)
            wd->signals.items[i].logged = false;
      }

      for (unsigned i = 0; i < count; i++) {
         wave_signal_t *ws = wave_get_signal(wd, signals[i]);
         if (ws == NULL || ws->logged == on)
            continue;
         else if (wd->begun)
            return false;

         ws->logged = on;
      }

      wd->selected |= count > 0;
      return true;
   }

   const bool open = model_time_step_open(wd->model);

   data_array_t list = AINIT;
   for (unsigned i = 0; i < count; i++) {
      wave_signal_t *ws = wave_get_signal(wd, signals[i]);
      if (ws == NULL || ws->data == NULL || ws->logged == on)
         continue;

      ws->logged = on;
      wd->selected = true;

      if (on) {
         if (ws->data->watch != NULL)
            continue;   // Recording has not stopped yet

         fst_attach(wd, ws->data);
      }
      else if (open) {
         // More changes at this time may follow
         if (wd->stopping.count == 0)
            model_set_phase_cb(wd->model, END_TIME_STEP, wave_stop_logging_cb,
                               wd);

         APUSH(wd->stopping, ws->data);
         continue;
      }
      else
         fst_detach(wd, ws->data);

      APUSH(list, ws->data);
   }

   if (list.count > 0) {
      const uint64_t now = model_stop_time(wd->model);
      fst_emit_time(wd, now);
      fst_emit_recording(wd, &list, on);

      for (int i = 0; on && i < list.count; i++) {
         fst_data_t *data = list.items[i];
         fst_event_cb(now, data->signal, data->watch, data);
      }

      lvw_flush(wd->live);
      ACLEAR(list);
   }

   return true;
}

bool wave_dumper_has(wave_dumper_t *wd, rt_signal_t *s)
{
   // True if the signal is or could be recorded
   const wave_signal_t *ws = wave_get_signal(wd, s);
   return ws != NULL
      && (ws->data != NULL || (wd->live == NULL && !(wd->begun && ws->logged)));
}

bool wave_dumper_is_logged(wave_dumper_t *wd, rt_signal_t *s)
{
   const wave_signal_t *ws = wave_get_signal(wd, s);
   return ws != NULL && ws->logged && (ws->data != NULL || !wd->begun);
}

wave_log_status_t wave_dumper_log_status(wave_dumper_t *wd)
{
   if (!wd->selected)
      return LOG_ALL;

   unsigned on = 0, off = 0;
   for (int i = 0; i < wd->signals.count; i++) {
      const wave_signal_t *ws = &(wd->signals.items[i]);
      if (wd->live != NULL && ws->data == NULL)
         continue;
      else if (ws->logged)
         on++;
      else
         off++;
   }

   if (on > 0 && off > 0)
      return LOG_SOME;
   else if (on > 0 || (off == 0 && !wd->lognone))
      return LOG_ALL;
   else
      return LOG_NONE;
}

void wave_dumper_flush(wave_dumper_t *wd)
{
   if (wd->live == NULL || wd->model == NULL)
      return;

   // Every time step before the current one is complete: tell the reader
   // that time has advanced to it and make all data so far visible.
   // Values for the current time step can still follow this record.
   const uint64_t now = model_stop_time(wd->model);
   if (now != wd->last_time) {
      lvw_EmitTimeChange(wd->live, now);
      wd->last_time = now;
   }
   lvw_flush(wd->live);
}

void wave_dumper_finish(wave_dumper_t *wd)
{
   if ((wd->fst_ctx != NULL || wd->live != NULL) && wd->model != NULL)
      fst_close(wd->model, wd);
}

static void wave_dumper_open(wave_dumper_t *wd, const char *file,
                             wave_format_t format)
{
   if (format == WAVE_FORMAT_LIVE) {
      wd->vcdfile = NULL;
      wd->tmpfst  = NULL;
      wd->live    = lvw_create(file);
      lvw_SetTimescale(wd->live, -15);
   }
   else if (format == WAVE_FORMAT_VCD) {
#if defined __CYGWIN__ || defined __MINGW32__
      const char *tmpdir = ".";
#else
      char tmpdir[PATH_MAX] = "/tmp/vcdXXXXXX";
      checked_sprintf(tmpdir, PATH_MAX, "%s/vcdXXXXXX",
                      getenv("TMPDIR") ?: "/tmp");
      if (mkdtemp(tmpdir) == NULL)
         fatal_errno("mkdtemp");
#endif

      wd->vcdfile = fopen(file, "wb");
      if (wd->vcdfile == NULL)
         fatal_errno("%s", file);

      wd->tmpfst  = xasprintf("%s" DIR_SEP "temp.fst", tmpdir);
      wd->fst_ctx = fstWriterCreate(wd->tmpfst, 1);
   }
   else {
      wd->vcdfile = NULL;
      wd->tmpfst  = NULL;
      wd->fst_ctx = fstWriterCreate(file, 1);
   }

   if (wd->live == NULL) {
      if (wd->fst_ctx == NULL)
         fatal("fstWriterCreate failed");

      fstWriterSetFileType(wd->fst_ctx, FST_FT_VHDL);
      fstWriterSetTimescale(wd->fst_ctx, -15);
      fstWriterSetVersion(wd->fst_ctx, PACKAGE_STRING);
      fstWriterSetPackType(wd->fst_ctx, 0);
      fstWriterSetRepackOnClose(wd->fst_ctx, 1);
      fstWriterSetParallelMode(wd->fst_ctx, 0);
   }
}

wave_dumper_t *wave_dumper_new(const char *file, const char *gtkw_file,
                               tree_t top, wave_format_t format)
{
   wave_dumper_t *wd = xcalloc(sizeof(wave_dumper_t));
   wd->top       = top;
   wd->last_time = UINT64_MAX;
   wd->typecache = hash_new(128);
   wd->file      = xstrdup(file);
   wd->format    = format;

   wave_dumper_open(wd, file, format);

   if (gtkw_file != NULL) {
      wd->gtkw = xcalloc(sizeof(gtkw_writer_t));
      if ((wd->gtkw->file = fopen(gtkw_file, "w")) == NULL)
         fatal_errno("%s", gtkw_file);

      wd->gtkw->hier   = tb_new();
      wd->gtkw->colour = 3;
   }

   return wd;
}

static void fst_free_dumped(wave_dumper_t *wd)
{
   for (int i = 0; i < wd->dumped.count; i++) {
      for (fst_data_t *it = wd->dumped.items[i], *next; it; it = next) {
         next = it->next;
         free(it->parts);
         free(it->last);
         free(it);
      }
   }
   ACLEAR(wd->dumped);
}

void wave_dumper_free(wave_dumper_t *wd)
{
   fst_free_dumped(wd);
   wave_dumper_unbind(wd);

   hash_free(wd->typecache);
   free(wd->file);
   free(wd);
}

void wave_dumper_restart_shell(wave_dumper_t *wd, rt_model_t *m, jit_t *jit)
{
   // The shell replaced the model with a new one at time zero: the old
   // model is still valid here but freed afterwards
   if (wd->live == NULL && wd->fst_ctx == NULL)
      return;   // Already closed

   if (wd->live != NULL)
      lvw_restart(wd->live);
   else if (wd->begun) {
      // An FST or VCD file cannot go back in time so a new one is written
      fst_close(wd->model, wd);
      wave_dumper_open(wd, wd->file, wd->format);
   }

   fst_free_dumped(wd);

   // The same signals are logged
   wave_signals_t old = wd->signals;
   wd->signals = (wave_signals_t)AINIT;

   wave_dumper_unbind(wd);
   wave_dumper_bind(wd, m, jit);

   for (int i = 0; i < MIN(old.count, wd->signals.count); i++)
      wd->signals.items[i].logged = old.items[i].logged;

   ACLEAR(old);

   wave_dumper_begin_shell(wd);
}

void wave_include_glob(const char *glob)
{
   APUSH(incl, ((glob_t){ .text = strdup(glob), .len = strlen(glob) }));
}

void wave_exclude_glob(const char *glob)
{
   APUSH(excl, ((glob_t){ .text = strdup(glob), .len = strlen(glob) }));
}

static void wave_process_file(const char *fname, bool include)
{
   FILE *f = fopen(fname, "r");
   if (f == NULL)
      return;

   notef("%s signals from %s", include ? "including" : "excluding", fname);

   char line[1024];
   while (!feof(f) && (fgets(line, sizeof(line), f) != NULL)) {
      // Erase comments
      bool comment = false;
      for (char *p = line; *p != '\0'; p++) {
         if (*p == '#')
            comment = true;
         if (comment || (*p == '\r') || (*p == '\n'))
            *p = '\0';
      }

      char glob[1024];
      if (sscanf(line, " %1023s ", glob) == 1) {
         if (include)
            wave_include_glob(glob);
         else
            wave_exclude_glob(glob);
      }
   }

   fclose(f);
}

void wave_include_file(const char *base)
{
   char *inclf LOCAL = xasprintf("%s.include", base);
   wave_process_file(inclf, true);

   char *exclf LOCAL = xasprintf("%s.exclude", base);
   wave_process_file(exclf, false);
}

static bool wave_should_dump(rt_scope_t *scope, ident_t id)
{
   if (excl.count == 0 && incl.count == 0)
      return true;

   LOCAL_TEXT_BUF tb = tb_new();
   get_path_name(scope, tb);
   tb_append(tb, ':');
   tb_istr(tb, id);
   tb_downcase(tb);

   ident_t name = ident_new(tb_get(tb));

   for (int i = 0; i < excl.count; i++) {
      if (ident_glob(name, excl.items[i].text, excl.items[i].len))
         return false;
   }

   for (int i = 0; i < incl.count; i++) {
      if (ident_glob(name, incl.items[i].text, incl.items[i].len))
         return true;
   }

   return (incl.count == 0);
}
