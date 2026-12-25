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

// Value change dump files written by $dumpvars.  These are independent of
// the waveform written by the --wave option.

#include "util.h"
#include "array.h"
#include "diag.h"
#include "ident.h"
#include "jit/jit.h"
#include "rt/model.h"
#include "rt/structs.h"
#include "tree.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"
#include "vpi/vpi-model.h"
#include "vpi/vpi-priv.h"

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
   rt_signal_t *signal;
   vlog_node_t  decl;
   uint32_t     offset;
   unsigned     width;
   unsigned     code;
   bool         changed;
} dump_var_t;

typedef struct {
   rt_scope_t *scope;
   tree_t      decl;     // One variable or NULL for the whole scope
   int         levels;   // Zero for no limit
} dump_request_t;

typedef struct {
   FILE              *file;
   char              *name;
   rt_model_t        *model;
   int64_t            precision;
   int64_t            last_time;
   uint64_t           limit;
   A(dump_request_t)  requests;
   A(dump_var_t *)    vars;
   A(dump_var_t *)    changed;
   bool               started;
   bool               off;
   bool               full;          // Reached the size limit
   bool               pending;       // Will be called at end of time step
   const char        *checkpoint;    // Write all values with this keyword
} dump_file_t;

static dump_file_t dump;

static void dump_end_of_step_cb(rt_model_t *m, void *user);

static tree_t scope_hier(rt_scope_t *s)
{
   if (s->kind != SCOPE_INSTANCE || tree_decls(s->where) == 0)
      return NULL;

   tree_t hier = tree_decl(s->where, 0);
   return tree_kind(hier) == T_HIER ? hier : NULL;
}

static rt_scope_t *skip_component(rt_scope_t *s)
{
   // There is an implicit block inside each component instance

   tree_t hier = scope_hier(s);
   if (hier != NULL && tree_subkind(hier) == T_COMPONENT) {
      for (int i = 0; i < s->children.count; i++) {
         if (s->children.items[i]->kind == SCOPE_INSTANCE)
            return s->children.items[i];
      }
   }

   return s;
}

static rt_scope_t *find_child(rt_scope_t *s, ident_t name)
{
   for (int i = 0; i < s->children.count; i++) {
      rt_scope_t *c = s->children.items[i];
      if (c->kind == SCOPE_INSTANCE && ident_casecmp(tree_ident(c->where),
                                                     name))
         return skip_component(c);
   }

   return NULL;
}

static tree_t find_variable(rt_scope_t *s, ident_t name)
{
   if (s->kind != SCOPE_INSTANCE)
      return NULL;

   const int ndecls = tree_decls(s->where);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(s->where, i);
      if (tree_kind(d) != T_VERILOG)
         continue;

      vlog_node_t v = tree_vlog(d);
      const vlog_kind_t kind = vlog_kind(v);
      if ((kind == V_NET_DECL || kind == V_VAR_DECL) && vlog_ident(v) == name)
         return d;
   }

   return NULL;
}

static bool is_module_name(rt_scope_t *s, ident_t name)
{
   vlog_node_t body = vpi_scope_body(s);
   if (body == NULL || vlog_kind(body) != V_INST_BODY)
      return false;

   ident_t module = vlog_ident2(body);
   return module == name || ident_rfrom(module, '.') == name;
}

rt_scope_t *vpi_find_name(const char *path, tree_t *decl)
{
   // Search for a hierarchical name in the scope of the caller and then
   // in each of the enclosing scopes, see 1800-2023 section 23.8

   char *copy LOCAL = xstrdup(path), *saveptr;
   A(ident_t) names = AINIT;
   for (char *p = strtok_r(copy, ".", &saveptr); p;
        p = strtok_r(NULL, ".", &saveptr))
      APUSH(names, ident_new(p));

   rt_scope_t *result = NULL;
   if (decl != NULL)
      *decl = NULL;

   for (rt_scope_t *s = vpi_calling_scope();
        s != NULL && result == NULL && names.count > 0; s = s->parent) {
      rt_scope_t *it = find_child(s, names.items[0]);
      int pos = 1;
      if (it == NULL && s->kind == SCOPE_INSTANCE
          && (ident_casecmp(tree_ident(s->where), names.items[0])
              || is_module_name(s, names.items[0])))
         it = s;
      else if (it == NULL)
         it = s, pos = 0;

      for (; it != NULL && pos < names.count; pos++) {
         rt_scope_t *child = find_child(it, names.items[pos]);
         if (child == NULL && pos + 1 == names.count && decl != NULL
             && (*decl = find_variable(it, names.items[pos])) != NULL)
            break;

         it = child;
      }

      result = it;
   }

   ACLEAR(names);
   return result;
}

static const char *var_code(unsigned n, char *buf, size_t len)
{
   // Any printable characters except for space
   size_t pos = 0;
   do {
      assert(pos + 1 < len);
      buf[pos++] = '!' + n % 94;
      n /= 94;
   } while (n > 0);

   buf[pos] = '\0';
   return buf;
}

static void dump_time(void)
{
   const int64_t now = model_now(dump.model, NULL) / dump.precision;
   if (now != dump.last_time) {
      fprintf(dump.file, "#%"PRIi64"\n", now);
      dump.last_time = now;
   }
}

static void dump_value(dump_var_t *dv, bool off)
{
   static const char map[] = { '0', '1', 'z', 'x' };

   char code[8];
   var_code(dv->code, code, sizeof(code));

   const uint8_t *value = signal_value(dv->signal);

   if (signal_size(dv->signal) == sizeof(double)) {
      if (!off) {
         const double real =
            unaligned_load(value + dv->offset * sizeof(double), double);
         fprintf(dump.file, "r%.16g %s\n", real, code);
      }
      return;
   }

   value += dv->offset;

   if (dv->width == 1) {
      fprintf(dump.file, "%c%s\n", off ? 'x' : map[*value & 3], code);
      return;
   }

   fputc('b', dump.file);

   if (off)
      fputc('x', dump.file);
   else {
      // Remove the digits which are implied by extending the first
      unsigned pos = 0;
      for (; pos + 1 < dv->width; pos++) {
         const char this = map[value[pos] & 3], next = map[value[pos + 1] & 3];
         if (this == '1' || (this != next && !(this == '0' && next == '1')))
            break;
      }

      for (; pos < dv->width; pos++)
         fputc(map[value[pos] & 3], dump.file);
   }

   fprintf(dump.file, " %s\n", code);
}

static void dump_all_values(const char *keyword, bool off)
{
   dump_time();

   fprintf(dump.file, "%s\n", keyword);
   for (int i = 0; i < dump.vars.count; i++)
      dump_value(dump.vars.items[i], off);
   fprintf(dump.file, "$end\n");
}

static void dump_schedule(void)
{
   if (dump.pending)
      return;

   dump.model = get_model();
   dump.pending = true;
   model_set_phase_cb(dump.model, END_TIME_STEP, dump_end_of_step_cb, NULL);
}

static void dump_event_cb(uint64_t now, rt_signal_t *s, rt_watch_t *w,
                          void *user)
{
   dump_var_t *dv = user;
   if (!dv->changed && !dump.off && !dump.full) {
      dv->changed = true;
      APUSH(dump.changed, dv);
      dump_schedule();
   }
}

static const char *var_type(vlog_node_t v)
{
   if (vlog_kind(v) == V_NET_DECL) {
      switch (vlog_subkind(v)) {
      case V_NET_TRI:     return "tri";
      case V_NET_TRI0:    return "tri0";
      case V_NET_TRI1:    return "tri1";
      case V_NET_TRIAND:  return "triand";
      case V_NET_TRIOR:   return "trior";
      case V_NET_TRIREG:  return "trireg";
      case V_NET_WAND:    return "wand";
      case V_NET_WOR:     return "wor";
      case V_NET_SUPPLY0: return "supply0";
      case V_NET_SUPPLY1: return "supply1";
      default:            return "wire";
      }
   }

   vlog_node_t type = vlog_type(v);
   if (vlog_kind(type) != V_DATA_TYPE)
      return "reg";

   switch (vlog_subkind(type)) {
   case DT_INTEGER:
   case DT_INT:      return "integer";
   case DT_TIME:     return "time";
   default:          return "reg";
   }
}

static void dump_declare(rt_scope_t *s, tree_t wrap)
{
   vlog_node_t v = tree_vlog(wrap);

   uint32_t offset;
   rt_signal_t *signal = find_signal(s, wrap, &offset);
   if (signal == NULL || vlog_ranges(v) > 0)
      return;   // Memories are not dumped

   const bool is_real = signal_size(signal) == sizeof(double);
   if (!is_real && signal_size(signal) != 1)
      return;

   dump_var_t *dv = xcalloc(sizeof(dump_var_t));
   dv->signal = signal;
   dv->decl   = v;
   dv->offset = offset;
   dv->width  = is_real ? 1 : vlog_size(vlog_type(v));
   dv->code   = dump.vars.count;

   APUSH(dump.vars, dv);

   char code[8];
   var_code(dv->code, code, sizeof(code));

   fprintf(dump.file, "$var %s %u %s %s", is_real ? "real" : var_type(v),
           is_real ? 64 : dv->width, code, istr(vlog_ident(v)));

   vlog_node_t type = vlog_type(v);
   if (dv->width == 1 || strcmp(var_type(v), "integer") == 0
       || strcmp(var_type(v), "time") == 0)
      ;   // The range is implied
   else if (vlog_kind(type) == V_DATA_TYPE && vlog_ranges(type) == 1) {
      int64_t left, right;
      vlog_bounds(vlog_range(type, 0), &left, &right);
      fprintf(dump.file, " [%"PRIi64":%"PRIi64"]", left, right);
   }
   else
      fprintf(dump.file, " [%u:0]", dv->width - 1);

   fprintf(dump.file, " $end\n");

   rt_watch_t *w = watch_new(dump.model, dump_event_cb, dv,
                             WATCH_POSTPONED, 1);
   model_set_event_cb(dump.model, signal, offset, dv->width, w);
}

static bool find_requests(rt_scope_t *s, bool *all)
{
   // True if anything in or below this scope should be dumped

   bool inside = false;
   *all = false;

   for (int i = 0; i < dump.requests.count; i++) {
      const dump_request_t *r = &(dump.requests.items[i]);

      int distance = 0;
      rt_scope_t *it = s;
      for (; it != NULL && it != r->scope; it = it->parent) {
         tree_t hier = scope_hier(it);
         if (hier == NULL || tree_subkind(hier) != T_COMPONENT)
            distance++;
      }

      if (it != NULL && r->decl == NULL
          && (r->levels == 0 || distance < r->levels))
         *all = inside = true;

      for (it = r->scope; it != NULL && it != s; it = it->parent);

      if (it != NULL)
         inside = true;   // Must open the scopes on the path to it
   }

   return inside;
}

static bool is_requested(tree_t decl)
{
   for (int i = 0; i < dump.requests.count; i++) {
      if (dump.requests.items[i].decl == decl)
         return true;
   }

   return false;
}

static void dump_scope(rt_scope_t *s)
{
   if (s->kind != SCOPE_INSTANCE)
      return;

   rt_scope_t *inner = skip_component(s);

   bool all;
   if (!find_requests(inner, &all))
      return;

   fprintf(dump.file, "$scope module %s $end\n",
           istr(tree_ident(s->where)));

   const int ndecls = tree_decls(inner->where);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(inner->where, i);
      if (tree_kind(d) != T_VERILOG)
         continue;

      const vlog_kind_t dkind = vlog_kind(tree_vlog(d));
      if ((dkind == V_NET_DECL || dkind == V_VAR_DECL)
          && (all || is_requested(d)))
         dump_declare(inner, d);
   }

   for (int i = 0; i < inner->children.count; i++)
      dump_scope(inner->children.items[i]);

   fprintf(dump.file, "$upscope $end\n");
}

static void dump_start(void)
{
   const char *name = dump.name ?: "dump.vcd";
   dump.file = fopen(name, "wb");
   if (dump.file == NULL) {
      error_at(NULL, "cannot open dump file %s: %s", name, strerror(errno));
      dump.full = true;
      return;
   }

   // The precision is a power of ten femtoseconds
   static const char *units[] = { "fs", "ps", "ns", "us", "ms", "s" };
   const int exponent = vpi_get(vpiTimePrecision, NULL) + 15;
   dump.precision = 1;
   for (int i = 0; i < exponent; i++)
      dump.precision *= 10;

   dump.last_time = -1;

   fprintf(dump.file, "$version\n\t%s\n$end\n", PACKAGE_STRING);
   fprintf(dump.file, "$timescale\n\t%s%s\n$end\n",
           exponent % 3 == 0 ? "1" : (exponent % 3 == 1 ? "10" : "100"),
           units[exponent / 3]);

   rt_scope_t *root = root_scope(dump.model);
   for (int i = 0; i < root->children.count; i++)
      dump_scope(root->children.items[i]);

   fprintf(dump.file, "$enddefinitions $end\n");
}

static void dump_end_of_step_cb(rt_model_t *m, void *user)
{
   dump.pending = false;

   if (!dump.started) {
      if (dump.requests.count == 0)
         return;

      dump.started = true;
      dump_start();

      if (dump.file != NULL)
         dump_all_values("$dumpvars", dump.off);
   }
   else if (dump.checkpoint != NULL && !dump.full)
      dump_all_values(dump.checkpoint, dump.off);
   else if (dump.changed.count > 0 && !dump.full && !dump.off) {
      dump_time();
      for (int i = 0; i < dump.changed.count; i++)
         dump_value(dump.changed.items[i], false);
   }

   for (int i = 0; i < dump.changed.count; i++)
      dump.changed.items[i]->changed = false;

   ARESIZE(dump.changed, 0);
   dump.checkpoint = NULL;

   if (dump.limit > 0 && !dump.full && dump.file != NULL
       && ftell(dump.file) >= dump.limit) {
      fprintf(dump.file, "$comment dump limit reached $end\n");
      warnf("stopped writing %s after reaching the limit of %"PRIu64" bytes",
            dump.name ?: "dump.vcd", dump.limit);
      dump.full = true;
   }
}

void vpi_dump_file(const char *name)
{
   if (dump.started) {
      jit_msg(NULL, DIAG_WARN, "$dumpfile has no effect after $dumpvars");
      return;
   }

   free(dump.name);
   dump.name = xstrdup(name);
}

void vpi_dump_vars(int levels, const char *path)
{
   if (dump.started) {
      jit_msg(NULL, DIAG_WARN, "ignoring $dumpvars after the dump started");
      return;
   }

   dump_request_t r = { .levels = levels };
   if (path == NULL)
      r.scope = root_scope(get_model());
   else if ((r.scope = vpi_find_name(path, &(r.decl))) == NULL) {
      jit_msg(NULL, DIAG_WARN, "cannot find %s for $dumpvars", path);
      return;
   }

   APUSH(dump.requests, r);
   dump_schedule();
}

void vpi_dump_enable(bool enable)
{
   if (dump.off != !enable) {
      dump.off = !enable;

      if (dump.started) {
         dump.checkpoint = enable ? "$dumpon" : "$dumpoff";
         dump_schedule();
      }
   }
}

void vpi_dump_all(void)
{
   if (dump.started && !dump.off && dump.checkpoint == NULL) {
      dump.checkpoint = "$dumpall";
      dump_schedule();
   }
}

void vpi_dump_limit(uint64_t limit)
{
   dump.limit = limit;
}

void vpi_dump_flush(void)
{
   if (dump.file != NULL)
      fflush(dump.file);
}

void vpi_dump_free(void)
{
   if (dump.file != NULL) {
      // Record the time at the end of simulation
      if (!dump.full)
         dump_time();

      fclose(dump.file);
   }

   for (int i = 0; i < dump.vars.count; i++)
      free(dump.vars.items[i]);

   ACLEAR(dump.vars);
   ACLEAR(dump.changed);
   ACLEAR(dump.requests);
   free(dump.name);

   dump = (dump_file_t){};
}
