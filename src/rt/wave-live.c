//
//  Copyright (C) 2026  Nick Gasson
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
#include "rt/wave-live.h"

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Records are collected in a buffer which is written at the end of a
// record once it contains at least LVW_WRITE_MIN bytes.  A larger value
// saves little time but the values of a slow simulation would then appear
// later in a reader that shows the file while it grows.
#define LVW_BUFFER_SZ 65536
#define LVW_WRITE_MIN 4096

typedef struct {
   char     kind;   // 'L', 'R' or 'S'
   uint32_t width;  // bits for 'L'
} lvw_handle_t;

typedef struct _lvw {
   FILE         *file;       // Not written with stdio, see lvw_write
   char         *path;
   lvw_t        *next;       // List of all open files
   lvw_handle_t *handles;   // indexed by handle - 1
   unsigned      nhandles;
   unsigned      maxhandles;
   bool          defs_ended;
   unsigned      base;       // Added to handles in value records
   unsigned      replayed;   // Variables created again after a restart
   bool          replay;
   bool          failed;     // Could not write to the file
   unsigned      wptr;
   char          buffer[LVW_BUFFER_SZ];
} lvw_t;

static lvw_t *open_files = NULL;

static void lvw_write(lvw_t *lw, const char *data, size_t size)
{
   while (size > 0 && !lw->failed) {
      const ssize_t nbytes =
         write(fileno(lw->file), data, MIN(size, 0x10000000));
      if (nbytes > 0) {
         data += nbytes;
         size -= nbytes;
      }
      else if (nbytes == 0 || errno != EINTR) {
         // Nothing is written after this so the file has no gaps
         lw->failed = true;
         errorf("the waveform in %s is not complete: %s", lw->path,
                strerror(nbytes == 0 ? ENOSPC : errno));
      }
   }
}

static void lvw_put_bytes(lvw_t *lw, const char *data, size_t size)
{
   if (size > LVW_BUFFER_SZ - lw->wptr) {
      lvw_flush(lw);

      if (size > LVW_BUFFER_SZ) {
         lvw_write(lw, data, size);
         return;
      }
   }

   memcpy(lw->buffer + lw->wptr, data, size);
   lw->wptr += size;
}

static inline void lvw_put_char(lvw_t *lw, char ch)
{
   if (lw->wptr == LVW_BUFFER_SZ)
      lvw_flush(lw);

   lw->buffer[lw->wptr++] = ch;
}

static void lvw_put_number(lvw_t *lw, uint64_t value)
{
   char tmp[20], *p = tmp + sizeof(tmp);
   do {
      *--p = '0' + value % 10;
      value /= 10;
   } while (value > 0);

   lvw_put_bytes(lw, p, tmp + sizeof(tmp) - p);
}

__attribute__((format(printf, 2, 3)))
static void lvw_printf(lvw_t *lw, const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);
   char *str LOCAL = xvasprintf(fmt, ap);
   va_end(ap);

   lvw_put_bytes(lw, str, strlen(str));
}

static void lvw_end_record(lvw_t *lw)
{
   lvw_put_char(lw, '\n');

   if (lw->wptr >= LVW_WRITE_MIN)
      lvw_flush(lw);
}

static void lvw_atexit(void)
{
   // The simulation may end without a call of lvw_close
   for (lvw_t *it = open_files; it; it = it->next)
      lvw_flush(it);
}

lvw_t *lvw_create(const char *path)
{
   lvw_t *lw = xcalloc(sizeof(lvw_t));
   lw->file = fopen(path, "wb");
   if (lw->file == NULL)
      fatal_errno("%s", path);

   lw->path = xstrdup(path);

   static bool registered = false;
   if (!registered) {
      call_at_exit(lvw_atexit);
      registered = true;
   }

   lw->next = open_files;
   open_files = lw;

   lvw_printf(lw, "LVW 1");
   lvw_end_record(lw);
   return lw;
}

void lvw_flush(lvw_t *lw)
{
   lvw_write(lw, lw->buffer, lw->wptr);
   lw->wptr = 0;
}

void lvw_close(lvw_t *lw)
{
   lvw_flush(lw);
   fclose(lw->file);

   lvw_t **p = &open_files;
   for (; *p != lw; p = &((*p)->next))
      ;
   *p = lw->next;

   free(lw->path);
   free(lw->handles);
   free(lw);
}

void lvw_end_defs(lvw_t *lw)
{
   if (lw->replay) {
      if (lw->replayed != lw->nhandles)
         fatal_trace("restart created %u variables instead of %u",
                     lw->replayed, lw->nhandles);

      lw->replay = false;
   }

   if (!lw->defs_ended) {
      lvw_put_char(lw, 'E');
      lvw_end_record(lw);
      lw->defs_ended = true;
   }
}

void lvw_restart(lvw_t *lw)
{
   // The values written so far belong to an earlier run.  The variables
   // are not defined again but value records give them new handle
   // numbers so that a reader which does not know this record skips the
   // new values instead of adding them to the old ones.
   lw->base += lw->nhandles;
   lw->replayed = 0;
   lw->replay = true;

   lvw_printf(lw, "R %u", lw->base);
   lvw_end_record(lw);
}

void lvw_SetTimescale(lvw_t *lw, int exponent)
{
   lvw_printf(lw, "TS %d", exponent);
   lvw_end_record(lw);
}

void lvw_SetScope(lvw_t *lw, enum fstScopeType type, const char *name,
                  const char *component)
{
   if (lw->replay)
      return;

   lvw_printf(lw, "S %d %s", (int)type, name);
   lvw_end_record(lw);
}

void lvw_SetUpscope(lvw_t *lw)
{
   if (lw->replay)
      return;

   lvw_put_char(lw, 'U');
   lvw_end_record(lw);
}

void lvw_SetAttrEnd(lvw_t *lw)
{
   // Attributes (array groupings) carry no information the viewer needs
}

void lvw_SetSourceStem(lvw_t *lw, const char *path, unsigned int line,
                       unsigned int use_realpath)
{
}

fstHandle lvw_CreateVar2(lvw_t *lw, enum fstVarType vt, enum fstVarDir vd,
                         uint32_t len, const char *name, fstHandle alias,
                         const char *type, enum fstSupplementalVarType svt,
                         enum fstSupplementalDataType sdt)
{
   char kind;
   switch (vt) {
   case FST_VT_VCD_REAL:
   case FST_VT_VCD_REAL_PARAMETER:
   case FST_VT_SV_SHORTREAL:
      kind = 'R';
      break;
   case FST_VT_GEN_STRING:
      kind = 'S';
      break;
   default:
      kind = 'L';
      break;
   }

   if (lw->replay) {
      // The same variables are created again in the same order
      if (alias != 0)
         return alias;
      else if (lw->replayed == lw->nhandles
               || lw->handles[lw->replayed].kind != kind
               || lw->handles[lw->replayed].width != len)
         fatal_trace("variable %s differs after restart", name);

      return ++lw->replayed;
   }

   fstHandle h = alias;
   if (h == 0) {
      if (lw->nhandles == lw->maxhandles) {
         lw->maxhandles = MAX(64, lw->maxhandles * 2);
         lw->handles = xrealloc_array(lw->handles, lw->maxhandles,
                                      sizeof(lvw_handle_t));
      }
      h = ++lw->nhandles;
      lw->handles[h - 1].kind  = kind;
      lw->handles[h - 1].width = len;
   }

   lvw_printf(lw, "V %u %d %u %c %s", (unsigned)h, (int)vt, (unsigned)len,
              kind, name);
   lvw_end_record(lw);

   static const char *const dirs[] = {
      [FST_VD_IMPLICIT] = "internal",
      [FST_VD_INPUT]    = "in",
      [FST_VD_OUTPUT]   = "out",
      [FST_VD_INOUT]    = "inout",
      [FST_VD_BUFFER]   = "buffer",
      [FST_VD_LINKAGE]  = "linkage",
   };
   assert(vd < ARRAY_LEN(dirs));
   lvw_printf(lw, "D %s", dirs[vd]);
   lvw_end_record(lw);

   return h;
}

fstEnumHandle lvw_CreateEnumTable(lvw_t *lw, const char *name,
                                  uint32_t elem_count, unsigned int min_valbits,
                                  const char **literal_arr,
                                  const char **val_arr)
{
   return 0;
}

void lvw_EmitEnumTableRef(lvw_t *lw, fstEnumHandle handle)
{
}

void lvw_EmitRecording(lvw_t *lw, fstHandle first, unsigned count, bool on)
{
   lvw_end_defs(lw);
   assert(first >= 1 && count >= 1 && first + count - 1 <= lw->nhandles);
   lvw_printf(lw, "W %u %u %d", (unsigned)first + lw->base, count, on);
   lvw_end_record(lw);
}

void lvw_EmitTimeChange(lvw_t *lw, uint64_t tim)
{
   lvw_end_defs(lw);
   lvw_put_char(lw, '#');
   lvw_put_number(lw, tim);
   lvw_end_record(lw);
}

void lvw_EmitValueChange(lvw_t *lw, fstHandle handle, const void *val)
{
   lvw_end_defs(lw);
   assert(handle >= 1 && handle <= lw->nhandles);
   const lvw_handle_t *h = &(lw->handles[handle - 1]);

   lvw_put_number(lw, (unsigned)handle + lw->base);

   if (h->kind == 'R') {
      double d;
      memcpy(&d, val, sizeof(d));

      char tmp[32];
      lvw_put_bytes(lw, tmp, checked_sprintf(tmp, sizeof(tmp), " R %.17g", d));
   }
   else {
      // The value is exactly 'width' characters and is not always
      // NUL terminated
      lvw_put_bytes(lw, " L ", 3);
      lvw_put_bytes(lw, val, h->width);
   }

   lvw_end_record(lw);
}

void lvw_EmitVariableLengthValueChange(lvw_t *lw, fstHandle handle,
                                       const void *val, uint32_t len)
{
   lvw_end_defs(lw);
   assert(handle >= 1 && handle <= lw->nhandles);

   lvw_put_number(lw, (unsigned)handle + lw->base);
   lvw_put_bytes(lw, " S ", 3);

   const char *p = val;
   for (uint32_t i = 0; i < len; i++) {
      switch (p[i]) {
      case '\n': lvw_put_bytes(lw, "\\n", 2); break;
      case '\r': lvw_put_bytes(lw, "\\r", 2); break;
      case '\\': lvw_put_bytes(lw, "\\\\", 2); break;
      default: lvw_put_char(lw, p[i]); break;
      }
   }
   lvw_end_record(lw);
}
