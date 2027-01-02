//
//  Copyright (C) 2027  Nick Gasson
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

// Changes the delays and the limits of the timing checks in Verilog
// instances to those in an SDF file, see 1800-2023 section 32.  The
// generics of VITAL models are changed by the elaboration instead.

#include "util.h"
#include "array.h"
#include "diag.h"
#include "hash.h"
#include "ident.h"
#include "jit/jit.h"
#include "option.h"
#include "rt/model.h"
#include "rt/mspace.h"
#include "rt/structs.h"
#include "scan.h"
#include "sdf/sdf-phase.h"
#include "sdf/sdf-util.h"
#include "tree.h"
#include "type.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PATH_VALUES   12     // Delays for each transition
#define TCHECK_VALUES 2      // Limit and threshold

typedef struct {
   const sdf_cell_t  *cell;
   const sdf_entry_t *entry;
   bool               tcheck;
} sdf_item_t;

typedef struct {
   rt_model_t *model;
   jit_t      *jit;
   rt_scope_t *base;
   hash_t     *children;    // Scopes by name for each scope
   hset_t     *wide;        // Delays which are for several input bits
   double      scale;
   bool        elaborated;  // File was also read by the elaboration
} annotate_t;

typedef struct {
   rt_scope_t  *scope;
   vlog_node_t  body;
   int64_t      precision;
   const char  *name;
} sdf_target_t;

typedef struct {
   vlog_node_t node;
   int64_t    *table;
} sdf_table_t;

static vlog_node_t scope_module(rt_scope_t *s)
{
   if (s->kind != SCOPE_INSTANCE)
      return NULL;

   vlog_node_t body = vlog_block_body(s->where);
   return body != NULL && vlog_kind(body) == V_INST_BODY ? body : NULL;
}

static ident_t scope_key(const char *name)
{
   // Names of VHDL scopes are in upper case and the index of a generate
   // block may be in either kind of brackets

   LOCAL_TEXT_BUF tb = tb_new();
   for (const char *p = name; *p != '\0'; p++) {
      switch (*p) {
      case '(': tb_append(tb, '['); break;
      case ')': tb_append(tb, ']'); break;
      default:  tb_append(tb, *p); break;
      }
   }

   return ident_new(tb_get(tb));
}

static rt_scope_t *find_child(annotate_t *a, rt_scope_t *s, const char *name)
{
   hash_t *map = hash_get(a->children, s);
   if (map == NULL) {
      map = hash_new(MAX(16, s->children.count * 2));
      hash_put(a->children, s, map);

      for (int i = 0; i < s->children.count; i++) {
         rt_scope_t *c = s->children.items[i];
         if (c->kind == SCOPE_INSTANCE)
            hash_put(map, scope_key(istr(tree_ident(c->where))), c);
      }
   }

   rt_scope_t *child = hash_get(map, scope_key(name));
   if (child != NULL)
      return child;

   LOCAL_TEXT_BUF tb = tb_new();
   tb_cat(tb, name);
   tb_upcase(tb);

   child = hash_get(map, scope_key(tb_get(tb)));
   return child != NULL && scope_module(child) == NULL ? child : NULL;
}

static rt_scope_t *find_instance(annotate_t *a, rt_scope_t *s, ident_t path)
{
   if (path == NULL)
      return s;

   LOCAL_TEXT_BUF tb = tb_new();
   const char *rest = istr(path);
   for (bool first = true; rest != NULL && s != NULL; first = false) {
      rest = sdf_split_path(rest, tb);

      rt_scope_t *child = find_child(a, s, tb_get(tb));
      if (child == NULL && first
          && scope_key(istr(tree_ident(s->where))) == scope_key(tb_get(tb)))
         continue;   // Path starts from the scope itself

      if (child != NULL && scope_module(child) == NULL
          && child->children.count == 1
          && vlog_block_body(child->where) == NULL) {
         // The scope of a VHDL component contains the instance
         rt_scope_t *inst = child->children.items[0];
         if (inst->kind == SCOPE_INSTANCE
             && tree_ident(inst->where) == tree_ident(child->where))
            child = inst;
      }

      s = child;
   }

   return s;
}

static bool is_cell_type(rt_scope_t *s, ident_t name)
{
   if (scope_module(s) == NULL)
      return false;

   tree_t wrap = tree_ref(tree_decl(s->where, 0));
   return ident_casecmp(ident_rfrom(tree_ident(wrap), '.'), name);
}

static void sdf_warn(const sdf_entry_t *e, const char *fmt, ...)
   __attribute__((format(printf, 2, 3)));

static void sdf_warn(const sdf_entry_t *e, const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);

   diag_t *d = diag_new(DIAG_WARN, &(e->loc));
   diag_vprintf(d, fmt, ap);
   diag_emit(d);

   va_end(ap);
}

static void sdf_port_text(const sdf_port_t *p, text_buf_t *tb)
{
   static const char *const edges[] = {
      [S_EDGE_NONE] = "", [S_EDGE_POSEDGE] = "posedge ",
      [S_EDGE_NEGEDGE] = "negedge ",
   };

   tb_cat(tb, edges[p->edge]);
   tb_istr(tb, p->name);

   if (p->right != SDF_NO_INDEX)
      tb_printf(tb, "[%d:%d]", p->left, p->right);
   else if (p->left != SDF_NO_INDEX)
      tb_printf(tb, "[%d]", p->left);
}

static int64_t round_value(annotate_t *a, const sdf_target_t *t, int64_t value)
{
   // Delays are rounded to the precision of the module

   if (a->scale != 1.0)
      value = llround(value * a->scale);

   if (t->precision > 1) {
      const int64_t half = t->precision / 2;
      value = (value + (value < 0 ? -half : half)) / t->precision;
      value *= t->precision;
   }

   return value;
}

static void update_delays(annotate_t *a, const sdf_target_t *t,
                          const sdf_entry_t *e, bool longest, int64_t *table)
{
   // Delays which are not in the file keep the value they have, see IEEE
   // 1497 section 5.4.1

   enum { T01, T10, T0Z, TZ1, T1Z, TZ0, T0X, TX1, T1X, TX0, TXZ, TZX };

   static const uint8_t map1[] = { 0, 0, 0, 0, 0, 0 };
   static const uint8_t map2[] = { 0, 1, 0, 0, 1, 1 };
   static const uint8_t map3[] = { 0, 1, 2, 0, 2, 1 };
   static const uint8_t map6[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };

   const uint8_t *map;
   switch (e->nvalues) {
   case 0:  return;
   case 1:  map = map1; break;
   case 2:  map = map2; break;
   case 3:  map = map3; break;
   default: map = map6; break;
   }

   const int count = e->nvalues > 6 ? 12 : 6;
   bool changed = false;
   for (int i = 0; i < count; i++) {
      if (map[i] >= e->nvalues || !e->values[map[i]].present)
         continue;

      int64_t value = round_value(a, t, e->values[map[i]].value);
      if (e->increment)
         value += table[i];

      value = MAX(value, 0);
      table[i] = longest ? MAX(table[i], value) : value;
      changed = true;
   }

   if (changed && count == 6) {
      // See table 30-4 in the 1800-2023 standard
      table[T0X] = MIN(table[T01], table[T0Z]);
      table[TX1] = MAX(table[T01], table[TZ1]);
      table[T1X] = MIN(table[T10], table[T1Z]);
      table[TX0] = MAX(table[T10], table[TZ0]);
      table[TXZ] = MAX(table[T1Z], table[T0Z]);
      table[TZX] = MIN(table[TZ1], table[TZ0]);
   }
}

static int64_t *find_table(annotate_t *a, const sdf_target_t *t, int nth)
{
   // The tables are made by vlog_lower_sdf_tables

   void *frame = *mptr_get(t->scope->privdata);
   if (frame == NULL)
      return NULL;

   tree_t hier = tree_decl(t->scope->where, 0);
   jit_handle_t handle = jit_lazy_compile(a->jit, tree_ident2(hier));
   if (handle == JIT_HANDLE_INVALID)
      return NULL;

   char buf[32];
   checked_sprintf(buf, sizeof(buf), "$sdf$%d", nth);

   ident_t find = ident_new(buf), name;
   ptrdiff_t offset;
   for (int i = 0; jit_get_frame_var_info(a->jit, handle, i, &name, &offset);
        i++) {
      if (name == find)
         return frame + offset;
   }

   return NULL;
}

static vlog_node_t edge_terminal(vlog_node_t v, sdf_edge_t *edge)
{
   *edge = S_EDGE_NONE;

   if (vlog_kind(v) == V_EVENT) {
      switch (vlog_subkind(v)) {
      case V_EVENT_POSEDGE: *edge = S_EDGE_POSEDGE; break;
      case V_EVENT_NEGEDGE: *edge = S_EDGE_NEGEDGE; break;
      default: break;
      }

      return vlog_value(v);
   }

   return v;
}

static bool terminal_matches(vlog_node_t v, const sdf_port_t *p,
                             unsigned *first, unsigned *count)
{
   // Find which bits of the terminal are those of the port

   vlog_node_t ref = v;
   while (vlog_kind(ref) == V_BIT_SELECT || vlog_kind(ref) == V_PART_SELECT)
      ref = vlog_value(ref);

   if (vlog_kind(ref) != V_REF)
      return false;

   LOCAL_TEXT_BUF tb = tb_new();
   if (sdf_split_path(istr(p->name), tb) != NULL
       || strcmp(tb_get(tb), istr(vlog_ident(ref))) != 0)
      return false;

   int64_t left, right;
   const unsigned size = vlog_path_terminal(v, &left, &right);

   *first = 0;
   *count = size;

   if (p->left == SDF_NO_INDEX)
      return true;
   else if (left == VLOG_NO_INDEX)
      return false;

   const int64_t pright = p->right == SDF_NO_INDEX ? p->left : p->right;
   const int64_t low = MIN(left, right), high = MAX(left, right);
   if (p->left < low || p->left > high || pright < low || pright > high)
      return false;

   const unsigned a = llabs(p->left - left), b = llabs(pright - left);
   *first = MIN(a, b);
   *count = MAX(a, b) - *first + 1;
   return true;
}

static bool condition_matches(vlog_node_t v, ident_t cond)
{
   LOCAL_TEXT_BUF tb = tb_new();
   vlog_condition_text(v, tb);
   return strcmp(tb_get(tb), istr(cond)) == 0;
}

static bool path_condition_matches(vlog_node_t path, const sdf_entry_t *e)
{
   if (!e->cond)
      return true;   // All the paths between these ports
   else if (!vlog_has_value(path))
      return false;

   const bool ifnone = vlog_kind(vlog_value(path)) == V_EMPTY;
   if (e->expr == NULL)
      return ifnone;
   else
      return !ifnone && condition_matches(vlog_value(path), e->expr);
}

static bool annotate_path(annotate_t *a, const sdf_target_t *t,
                          const sdf_entry_t *e, vlog_node_t path, int nth)
{
   if (!path_condition_matches(path, e))
      return false;

   const bool parallel = vlog_subkind(path) == V_PATH_PARALLEL;
   const int nstmts = vlog_stmts(path);
   const int nparams = vlog_params(path);

   int64_t *table = NULL;
   bool found = false;
   for (int i = 0, before = 0; i < nstmts; i++) {
      vlog_node_t out = vlog_stmt(path, i);

      int64_t left, right;
      const int size = vlog_path_terminal(out, &left, &right);
      const int base = before;
      before += size;

      unsigned ofirst, ocount;
      if (!terminal_matches(out, &(e->ports[1]), &ofirst, &ocount))
         continue;

      for (int j = 0; j < nparams; j++) {
         sdf_edge_t edge;
         vlog_node_t in = edge_terminal(vlog_param(path, j), &edge);

         unsigned ifirst, icount;
         if (!terminal_matches(in, &(e->ports[0]), &ifirst, &icount))
            continue;
         else if (e->ports[0].edge != S_EDGE_NONE && e->ports[0].edge != edge)
            continue;

         const unsigned isize = vlog_path_terminal(in, &left, &right);

         if (table == NULL && (table = find_table(a, t, nth)) == NULL)
            return false;

         for (int k = ofirst; k < ofirst + ocount; k++) {
            if (parallel && (k < ifirst || k >= ifirst + icount))
               continue;

            int64_t *p = table + ((base + k) * nparams + j) * PATH_VALUES;

            // The bits of the input of a full connection have the same
            // delay so use the longest
            bool longest = false;
            if (!parallel && icount < isize) {
               longest = hset_contains(a->wide, p);
               hset_insert(a->wide, p);
            }

            update_delays(a, t, e, longest, p);
            found = true;
         }
      }
   }

   return found;
}

static bool tcheck_event_matches(vlog_node_t v, const sdf_port_t *p)
{
   assert(vlog_kind(v) == V_TCHECK_EVENT);

   sdf_edge_t edge;
   vlog_node_t sig = edge_terminal(vlog_param(v, 0), &edge);

   unsigned first, count;
   if (!terminal_matches(sig, p, &first, &count))
      return false;
   else if (p->edge != S_EDGE_NONE && edge != S_EDGE_NONE && p->edge != edge)
      return false;
   else if (p->cond == NULL)
      return true;
   else
      return vlog_params(v) > 1 && condition_matches(vlog_param(v, 1), p->cond);
}

static bool tcheck_matches(vlog_node_t t, const sdf_entry_t *e)
{
   // The two events of the timing check are the two ports in any order
   vlog_node_t a = vlog_param(t, 0), b = vlog_param(t, 1);

   switch (e->kind) {
   case S_TCHECK_WIDTH:
   case S_TCHECK_PERIOD:
      return tcheck_event_matches(a, &(e->ports[0]));   // Only one port
   default:
      return (tcheck_event_matches(a, &(e->ports[0]))
              && tcheck_event_matches(b, &(e->ports[1])))
         || (tcheck_event_matches(a, &(e->ports[1]))
             && tcheck_event_matches(b, &(e->ports[0])));
   }
}

static vlog_node_t tcheck_partner(vlog_node_t spec, int pos, int *other)
{
   // The parser makes two timing checks from $setuphold and $recrem

   vlog_node_t v = vlog_stmt(spec, pos);

   vlog_tcheck_kind_t find;
   switch (vlog_subkind(v)) {
   case V_TCHECK_SETUP:    find = V_TCHECK_HOLD; *other = pos + 1; break;
   case V_TCHECK_HOLD:     find = V_TCHECK_SETUP; *other = pos - 1; break;
   case V_TCHECK_RECOVERY: find = V_TCHECK_REMOVAL; *other = pos + 1; break;
   case V_TCHECK_REMOVAL:  find = V_TCHECK_RECOVERY; *other = pos - 1; break;
   default: return NULL;
   }

   if (*other < 0 || *other >= vlog_stmts(spec))
      return NULL;

   vlog_node_t p = vlog_stmt(spec, *other);
   if (vlog_kind(p) != V_TCHECK || vlog_subkind(p) != find
       || !loc_eq(vlog_loc(p), vlog_loc(v)))
      return NULL;

   return p;
}

static bool annotate_tcheck(annotate_t *a, const sdf_target_t *t,
                            const sdf_entry_t *e, vlog_node_t spec, int pos,
                            int nth)
{
   static const vlog_tcheck_kind_t map[][2] = {
      [S_TCHECK_SETUP]     = { V_TCHECK_SETUP, V_TCHECK_SETUP },
      [S_TCHECK_HOLD]      = { V_TCHECK_HOLD, V_TCHECK_HOLD },
      [S_TCHECK_SETUPHOLD] = { V_TCHECK_SETUP, V_TCHECK_HOLD },
      [S_TCHECK_RECOVERY]  = { V_TCHECK_RECOVERY, V_TCHECK_RECOVERY },
      [S_TCHECK_REMOVAL]   = { V_TCHECK_REMOVAL, V_TCHECK_REMOVAL },
      [S_TCHECK_RECREM]    = { V_TCHECK_RECOVERY, V_TCHECK_REMOVAL },
      [S_TCHECK_SKEW]      = { V_TCHECK_SKEW, V_TCHECK_SKEW },
      [S_TCHECK_WIDTH]     = { V_TCHECK_WIDTH, V_TCHECK_WIDTH },
      [S_TCHECK_PERIOD]    = { V_TCHECK_PERIOD, V_TCHECK_PERIOD },
   };

   vlog_node_t v = vlog_stmt(spec, pos);

   int which;
   if (e->kind >= ARRAY_LEN(map))
      return false;
   else if (vlog_subkind(v) == map[e->kind][0])
      which = 0;
   else if (vlog_subkind(v) == map[e->kind][1])
      which = 1;
   else
      return false;

   if (!tcheck_matches(v, e))
      return false;

   int64_t *table = find_table(a, t, nth);
   if (table == NULL)
      return false;

   if (!e->values[which].present)
      return true;

   int other;
   vlog_node_t partner = tcheck_partner(spec, pos, &other);

   int64_t limit = round_value(a, t, e->values[which].value);
   if (e->increment)
      limit += table[0];

   if (limit < 0 && partner == NULL) {
      sdf_warn(e, "a negative limit can only be used for $setuphold and "
               "$recrem, using zero");
      limit = 0;
   }

   table[0] = limit;

   if (partner != NULL) {
      // The other check does not fail when the events are closer than a
      // negative limit
      int64_t *ptable = find_table(a, t, nth + other - pos);
      if (ptable != NULL)
         ptable[1] = -limit;
   }

   return true;
}

static void annotate_port(annotate_t *a, const sdf_target_t *t,
                          const sdf_entry_t *e)
{
   // Delay from the driver of the net to this input port

   LOCAL_TEXT_BUF tb = tb_new();
   const sdf_port_t *p = &(e->ports[0]);
   const bool simple = sdf_split_path(istr(p->name), tb) == NULL;
   ident_t name = ident_new(tb_get(tb));

   vlog_node_t port = NULL;
   const int nports = vlog_ports(t->body);
   for (int i = 0; simple && port == NULL && i < nports; i++) {
      vlog_node_t ref = vlog_port(t->body, i);
      if (vlog_kind(ref) == V_REF && vlog_has_ref(ref)
          && vlog_kind(vlog_ref(ref)) == V_PORT_DECL
          && vlog_ident(vlog_ref(ref)) == name)
         port = ref;
   }

   if (port == NULL) {
      sdf_warn(e, "instance %s has no port %s", t->name, tb_get(tb));
      return;
   }

   unsigned first, count;
   if (!terminal_matches(port, p, &first, &count)) {
      sdf_warn(e, "port %s of instance %s does not have this index",
               tb_get(tb), t->name);
      return;
   }

   rt_signal_t *s = NULL;
   for (int i = 0; s == NULL && i < t->scope->signals.count; i++) {
      rt_signal_t *it = t->scope->signals.items[i];
      if (tree_ident(it->where) == name)
         s = it;
   }

   for (unsigned i = 0; i < count; i++) {
      int64_t *table = NULL;
      if (s != NULL)
         table = model_port_delay(a->model, s, first + i);

      if (table == NULL) {
         sdf_warn(e, "sorry, the delay of port %s of instance %s is not "
                  "supported as it is not connected to a net",
                  tb_get(tb), t->name);
         return;
      }

      update_delays(a, t, e, false, table);
   }
}

static void annotate_item(annotate_t *a, const sdf_target_t *t,
                          const sdf_item_t *item)
{
   const sdf_entry_t *e = item->entry;

   if (!item->tcheck) {
      switch (e->kind) {
      case S_DELAY_IOPATH:
         break;
      case S_DELAY_PORT:
         annotate_port(a, t, e);
         return;
      default:
         sdf_warn(e, "sorry, %s delays are not supported for Verilog "
                  "instances", e->kind == S_DELAY_DEVICE
                  ? "DEVICE" : "NETDELAY");
         return;
      }
   }

   bool found = false;
   const int nstmts = vlog_stmts(t->body);
   for (int i = 0, nth = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(t->body, i);
      if (vlog_kind(s) != V_SPECIFY)
         continue;

      const int nitems = vlog_stmts(s);
      for (int j = 0; j < nitems; j++, nth++) {
         vlog_node_t v = vlog_stmt(s, j);
         switch (vlog_kind(v)) {
         case V_PATH_DECL:
            if (!item->tcheck)
               found |= annotate_path(a, t, e, v, nth);
            break;
         case V_TCHECK:
            if (item->tcheck)
               found |= annotate_tcheck(a, t, e, s, j, nth);
            break;
         default:
            break;
         }
      }
   }

   if (!found) {
      LOCAL_TEXT_BUF tb = tb_new();
      if (e->cond && e->expr == NULL)
         tb_cat(tb, "CONDELSE ");
      sdf_port_text(&(e->ports[0]), tb);
      if (e->ports[1].name != NULL) {
         tb_cat(tb, item->tcheck ? " " : " to ");
         sdf_port_text(&(e->ports[1]), tb);
      }

      sdf_warn(e, "%s %s does not match a %s%s of instance %s",
               item->tcheck ? "timing check" : "path from", tb_get(tb),
               item->tcheck ? "timing check" : "module path",
               e->cond || e->ports[0].cond != NULL || e->ports[1].cond != NULL
               ? " with this condition" : "", t->name);
   }
}

static void annotate_scope(annotate_t *a, rt_scope_t *s,
                           const sdf_item_t *items, int count)
{
   vlog_node_t body = scope_module(s);
   if (body == NULL)
      return;   // The generics of VITAL models are set by the elaboration

   LOCAL_TEXT_BUF tb = tb_new();
   get_instance_name(s, tb);

   sdf_target_t t = {
      .scope = s,
      .body  = body,
      .name  = tb_get(tb),
   };

   int64_t unit;
   vlog_unpack_time_scale(vlog_ival(body), &unit, &t.precision);

   for (int i = 0; i < count; i++)
      annotate_item(a, &t, &(items[i]));
}

static void annotate_cell_type(annotate_t *a, rt_scope_t *s, ident_t name,
                               const sdf_item_t *items, int count)
{
   if (is_cell_type(s, name))
      annotate_scope(a, s, items, count);

   for (int i = 0; i < s->children.count; i++) {
      rt_scope_t *c = s->children.items[i];
      if (c->kind == SCOPE_INSTANCE)
         annotate_cell_type(a, c, name, items, count);
   }
}

static int compare_items(const void *a, const void *b)
{
   const sdf_item_t *ia = a, *ib = b;
   return ia->entry->seq < ib->entry->seq ? -1
      : ia->entry->seq > ib->entry->seq;
}

static void annotate_file(annotate_t *a, const sdf_file_t *sdf)
{
   // A later entry replaces the value of those before it

   A(sdf_item_t) items = AINIT;

   for (int i = 0; i < sdf->cells.count; i++) {
      const sdf_cell_t *cell = sdf->cells.items[i];

      for (int j = 0; j < cell->delays.count; j++) {
         const sdf_item_t item = { cell, &(cell->delays.items[j]), false };
         APUSH(items, item);
      }

      for (int j = 0; j < cell->tchecks.count; j++) {
         const sdf_item_t item = { cell, &(cell->tchecks.items[j]), true };
         APUSH(items, item);
      }
   }

   if (items.count > 0)
      qsort(items.items, items.count, sizeof(sdf_item_t), compare_items);

   for (int i = 0, next; i < items.count; i = next) {
      const sdf_cell_t *cell = items.items[i].cell;
      for (next = i + 1; next < items.count
              && items.items[next].cell == cell; next++)
         ;

      const sdf_item_t *first = &(items.items[i]);

      if (cell->instance != NULL && icmp(cell->instance, "*"))
         annotate_cell_type(a, a->base, cell->celltype, first, next - i);
      else {
         rt_scope_t *s = find_instance(a, a->base, cell->instance);
         if (s != NULL)
            annotate_scope(a, s, first, next - i);
         else if (!a->elaborated)
            sdf_warn(first->entry, "cannot find instance %s",
                     istr(cell->instance));
      }
   }

   ACLEAR(items);
}

static void annotate_with(rt_model_t *m, rt_scope_t *base, ident_t region,
                          const char *file, sdf_flags_t spec, double scale,
                          bool elaborated)
{
   int fd = open(file, O_RDONLY);
   if (fd < 0) {
      errorf("cannot open SDF file %s: %s", file, strerror(errno));
      return;
   }

   file_info_t info;
   if (!get_handle_info(fd, &info) || info.type != FILE_REGULAR) {
      errorf("SDF file %s is not a regular file", file);
      close(fd);
      return;
   }

   // The contents are also used by messages about locations in this file
   const void *map = info.size > 0 ? map_file(fd, info.size) : NULL;
   input_from_buffer(map, info.size, loc_file_ref(file, map), SOURCE_SDF);
   close(fd);

   sdf_file_t *sdf = sdf_parse(file, spec);
   if (sdf == NULL)
      return;

   annotate_t a = {
      .model      = m,
      .jit        = model_get_jit(m),
      .base       = base,
      .children   = hash_new(64),
      .wide       = hset_new(16),
      .scale      = scale,
      .elaborated = elaborated,
   };

   if ((a.base = find_instance(&a, base, region)) != NULL)
      annotate_file(&a, sdf);

   hash_iter_t it = HASH_BEGIN;
   const void *key;
   void *value;
   while (hash_iter(a.children, &it, &key, &value))
      hash_free(value);

   hash_free(a.children);
   hset_free(a.wide);
   sdf_file_free(sdf);
}

void sdf_annotate(rt_model_t *m, rt_scope_t *s, const char *file, int column,
                  double scale)
{
   static const sdf_flags_t specs[] = {
      S_F_MIN_VALUES, S_F_TYP_VALUES, S_F_MAX_VALUES
   };

   annotate_with(m, s, NULL, file, specs[column], scale, false);
}

void sdf_annotate_all(rt_model_t *m)
{
   // The files of the elaboration option, one for each line

   const char *files = opt_get_str(OPT_SDF_FILES);
   if (files == NULL || !opt_get_int(OPT_SDF_ANNOTATE))
      return;

   rt_scope_t *root = root_scope(m);

   char *copy LOCAL = xstrdup(files), *saveptr;
   for (char *tok = strtok_r(copy, "\n", &saveptr); tok != NULL;
        tok = strtok_r(NULL, "\n", &saveptr)) {
      sdf_flags_t spec;
      ident_t scope;
      const char *file = sdf_parse_spec(tok, &spec, &scope);

      // The first blocks may be packages
      rt_scope_t *top = NULL;
      for (int j = 0; j < root->children.count; j++) {
         rt_scope_t *s = root->children.items[j];
         if (s->kind != SCOPE_INSTANCE)
            continue;

         vlog_node_t body = scope_module(s);
         if (body == NULL || !(vlog_flags(body) & VLOG_F_PACKAGE)) {
            top = s;
            break;
         }
      }

      if (top != NULL)
         annotate_with(m, top, scope, file, spec, 1.0, true);
   }
}
