//
//  Copyright (C) 2024-2025 Nick Gasson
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
#include "diag.h"
#include "hash.h"
#include "ident.h"
#include "rt/defs.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-util.h"
#include "vpi/vpi-model.h"

#include <assert.h>
#include <inttypes.h>
#include <string.h>
#include <stdlib.h>

typedef struct {
   vlog_node_t    mod;
   A(vlog_node_t) pending;    // Statements to add to the enclosing scope
   bool           late;       // Initial value depends on one of those
   A(unsigned)    scopes;     // Start of each scope in the above
   unsigned       nforces;
   unsigned       in_class;
} simp_ctx_t;

static vlog_node_t simp_net_decl(vlog_node_t decl, vlog_node_t mod)
{
   const vlog_net_kind_t kind = vlog_subkind(decl);
   const bool supply = kind == V_NET_SUPPLY0 || kind == V_NET_SUPPLY1;
   if (supply && vlog_ranges(decl) > 0) {
      vlog_node_t g = vlog_new(V_GATE_INST);
      vlog_set_loc(g, vlog_loc(decl));

      ident_t name = vlog_ident(decl);
      ident_t id = ident_prefix(name, ident_new("pull"), '#');
      vlog_set_ident(g, id);

      vlog_node_t s = vlog_new(V_STRENGTH);
      vlog_set_subkind(s, ST_SUPPLY);

      vlog_add_param(g, s);

      if (kind == V_NET_SUPPLY0)
         vlog_set_subkind(g, V_GATE_PULLDOWN);
      else
         vlog_set_subkind(g, V_GATE_PULLUP);

      vlog_node_t target = vlog_new(V_REF);
      vlog_set_loc(target, vlog_loc(decl));
      vlog_set_ident(target, name);
      vlog_set_ref(target, decl);

      vlog_set_target(g, target);

      vlog_add_stmt(mod, g);
   }
   else if ((supply || kind == V_NET_TRI0 || kind == V_NET_TRI1)
            && vlog_ranges(decl) == 0) {
      // A tri0 or tri1 net is pulled to 0 or 1 when nothing else drives
      // it, see 1800-2023 section 6.6.5, and each bit of a supply net
      // has the supply strength
      vlog_node_t a = vlog_new(V_ASSIGN);
      vlog_set_loc(a, vlog_loc(decl));

      ident_t name = vlog_ident(decl);
      vlog_set_ident(a, ident_prefix(name, ident_new("pull"), '#'));

      vlog_node_t s = vlog_new(V_STRENGTH);
      vlog_set_subkind(s, supply ? ST_SUPPLY : ST_PULLUP);
      vlog_add_param(a, s);

      vlog_node_t target = vlog_new(V_REF);
      vlog_set_loc(target, vlog_loc(decl));
      vlog_set_ident(target, name);
      vlog_set_ref(target, decl);
      vlog_set_target(a, target);

      // All ones or all zeros for any width: ~0 is extended to the width
      // of the target before it is inverted
      vlog_node_t zero = vlog_new(V_NUMBER);
      vlog_set_loc(zero, vlog_loc(decl));
      vlog_set_number(zero, number_from_int(0));

      if (kind == V_NET_TRI1 || kind == V_NET_SUPPLY1) {
         vlog_node_t ones = vlog_new(V_UNARY);
         vlog_set_loc(ones, vlog_loc(decl));
         vlog_set_subkind(ones, V_UNARY_BITNEG);
         vlog_set_value(ones, zero);
         vlog_set_value(a, ones);
      }
      else
         vlog_set_value(a, zero);

      vlog_add_stmt(mod, a);
   }

   return decl;
}

static vlog_node_t simp_port_decl(vlog_node_t v, vlog_node_t mod)
{
   if (vlog_has_ref(v))
      return v;
   else if (!vlog_has_type(v))
      return v;   // Item of a modport

   vlog_node_t dt = vlog_type(v), decl;
   if (is_implicit_data_type(dt)
       || (vlog_subkind(v) != V_PORT_OUTPUT && is_net_data_type(dt))) {
      // An input or inout port is a net unless declared with the var
      // keyword, see 1800-2023 section 23.2.2.3
      decl = vlog_new(V_NET_DECL);
      vlog_set_subkind(decl, V_NET_WIRE);
   }
   else
      decl = vlog_new(V_VAR_DECL);

   vlog_set_loc(decl, vlog_loc(v));
   vlog_set_ident(decl, vlog_ident(v));
   vlog_set_type(decl, vlog_type(v));

   const int nranges = vlog_ranges(v);
   for (int i = 0; i < nranges; i++)
      vlog_add_range(decl, vlog_range(v, i));

   // The default value of an input is only used if the port is not
   // connected, see 1800-2023 section 23.2.2.4
   if (vlog_has_value(v) && vlog_subkind(v) != V_PORT_INPUT)
      vlog_set_value(decl, vlog_value(v));

   vlog_set_ref(v, decl);
   vlog_add_decl(mod, decl);

   return v;
}

static void build_sensitivity(vlog_node_t ctrl, vlog_node_t v, hset_t *set,
                              bool is_comb);

static void build_index_sensitivity(vlog_node_t ctrl, vlog_node_t v,
                                    hset_t *set, bool is_comb)
{
   // Expressions used to select an element of the target of an assignment
   // are part of the sensitivity list, see 1800-2023 section 9.4.2.2

   switch (vlog_kind(v)) {
   case V_BIT_SELECT:
      {
         build_index_sensitivity(ctrl, vlog_value(v), set, is_comb);

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_sensitivity(ctrl, vlog_param(v, i), set, is_comb);
      }
      break;
   case V_PART_SELECT:
      build_index_sensitivity(ctrl, vlog_value(v), set, is_comb);
      build_sensitivity(ctrl, vlog_left(v), set, is_comb);
      build_sensitivity(ctrl, vlog_right(v), set, is_comb);
      break;
   case V_MEMBER_REF:
      build_index_sensitivity(ctrl, vlog_value(v), set, is_comb);
      break;
   case V_CONCAT:
   case V_STREAM:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_index_sensitivity(ctrl, vlog_param(v, i), set, is_comb);
      }
      break;
   default:
      break;
   }
}

static void build_decl_sensitivity(vlog_node_t ctrl, vlog_node_t v,
                                   hset_t *set, bool is_comb)
{
   // Local variables are ignored but not the expressions used to
   // initialise them

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      hset_insert(set, d);

      switch (vlog_kind(d)) {
      case V_VAR_DECL:
      case V_LOCAL_DECL:
         if (vlog_has_value(d))
            build_sensitivity(ctrl, vlog_value(d), set, is_comb);
         break;
      default:
         break;
      }
   }
}

static vlog_node_t select_base(vlog_node_t v)
{
   // The declaration of the object if all the parts are names or selects

   for (;; v = vlog_value(v)) {
      switch (vlog_kind(v)) {
      case V_REF:
         return vlog_has_ref(v) ? vlog_ref(v) : NULL;
      case V_BIT_SELECT:
      case V_PART_SELECT:
      case V_MEMBER_REF:
         break;
      default:
         return NULL;
      }
   }
}

static bool same_select(vlog_node_t a, vlog_node_t b)
{
   const vlog_kind_t kind = vlog_kind(a);
   if (a == b)
      return true;
   else if (kind != vlog_kind(b))
      return false;

   switch (kind) {
   case V_BIT_SELECT:
      {
         const int nparams = vlog_params(a);
         if (nparams != vlog_params(b))
            return false;

         for (int i = 0; i < nparams; i++) {
            if (!vlog_equal_node(vlog_param(a, i), vlog_param(b, i)))
               return false;
         }

         return same_select(vlog_value(a), vlog_value(b));
      }
   case V_PART_SELECT:
      return vlog_subkind(a) == vlog_subkind(b)
         && vlog_equal_node(vlog_left(a), vlog_left(b))
         && vlog_equal_node(vlog_right(a), vlog_right(b))
         && same_select(vlog_value(a), vlog_value(b));
   case V_MEMBER_REF:
      return vlog_has_ref(a) && vlog_has_ref(b)
         && vlog_ref(a) == vlog_ref(b)
         && same_select(vlog_value(a), vlog_value(b));
   case V_REF:
      return vlog_has_ref(a) && vlog_has_ref(b) && vlog_ref(a) == vlog_ref(b);
   default:
      return false;
   }
}

static bool has_event(vlog_node_t ctrl, vlog_node_t v)
{
   const int nparams = vlog_params(ctrl);
   for (int i = 0; i < nparams; i++) {
      if (same_select(vlog_value(vlog_param(ctrl, i)), v))
         return true;
   }

   return false;
}

static void ignore_loop_variables(vlog_node_t init, hset_t *set)
{
   // The loop does not depend on the earlier value of a variable which it
   // initialises.  Procedures which use the same variable for their loops
   // would otherwise resume each other forever.

   const int nstmts = vlog_stmts(init);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(init, i);
      if (vlog_kind(s) != V_BASSIGN)
         continue;

      vlog_node_t target = vlog_target(s);
      if (vlog_kind(target) == V_REF && vlog_has_ref(target)
          && !hset_contains(set, vlog_ref(target)))
         hset_insert(set, vlog_ref(target));
   }
}

static void build_sensitivity(vlog_node_t ctrl, vlog_node_t v, hset_t *set,
                              bool is_comb)
{
   const vlog_kind_t kind = vlog_kind(v);
   if (kind == V_BASSIGN || kind == V_NBASSIGN || kind == V_OP_ASSIGN
       || kind == V_ASSIGN || kind == V_FORCE)
      build_index_sensitivity(ctrl, vlog_target(v), set, is_comb);

   switch (vlog_kind(v)) {
   case V_NBASSIGN:
   case V_BASSIGN:
   case V_ASSIGN:
   case V_FORCE:
   case V_UNARY:
   case V_OP_ASSIGN:
      build_sensitivity(ctrl, vlog_value(v), set, is_comb);
      break;
   case V_BINARY:
      build_sensitivity(ctrl, vlog_left(v), set, is_comb);
      build_sensitivity(ctrl, vlog_right(v), set, is_comb);
      break;
   case V_REF:
      {
         vlog_node_t d = vlog_ref(v);
         if (hset_contains(set, d))
            break;

         hset_insert(set, d);

         if (vlog_is_handle_object(d) && !vlog_watch_array(v))
            break;
      }
      // Fall-through
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
   case V_HIER_REF:
      {
         vlog_node_t lsp = vlog_longest_static_prefix(v);
         if (lsp == v) {
            if (kind != V_REF && kind != V_HIER_REF) {
               // Local variables are ignored and the whole object may
               // already be in the list
               vlog_node_t base = select_base(v);
               if (base != NULL && hset_contains(set, base))
                  break;
               else if (has_event(ctrl, v))
                  break;
            }

            vlog_node_t e = vlog_new(V_EVENT);
            vlog_set_subkind(e, V_EVENT_LEVEL);
            vlog_set_value(e, v);
            vlog_set_loc(e, vlog_loc(ctrl));

            vlog_add_param(ctrl, e);
         }
         else if (kind != V_REF && kind != V_HIER_REF) {
            build_sensitivity(ctrl, vlog_value(v), set, is_comb);
            build_index_sensitivity(ctrl, v, set, is_comb);
         }
      }
      break;
   case V_CHECK:   // Only for a disable condition
      build_sensitivity(ctrl, vlog_value(v), set, is_comb);
      break;
   case V_NUMBER:
   case V_REAL:
   case V_STRING:
      break;
   case V_IF:
      {
         const int nconds = vlog_conds(v);
         for (int i = 0; i < nconds; i++)
            build_sensitivity(ctrl, vlog_cond(v, i), set, is_comb);
      }
      break;
   case V_COND:
      {
         if (vlog_has_value(v))
            build_sensitivity(ctrl, vlog_value(v), set, is_comb);

         const int nstmts = vlog_stmts(v);
         for (int i = 0; i < nstmts; i++)
            build_sensitivity(ctrl, vlog_stmt(v, i), set, is_comb);
      }
      break;
   case V_CASE:
   case V_WHILE:
   case V_DO_WHILE:
   case V_REPEAT:
      build_sensitivity(ctrl, vlog_value(v), set, is_comb);
      // Fall-through
   case V_TIMING:
   case V_FOREVER:
   case V_FOREACH:
      if (vlog_kind(v) == V_FOREACH && vlog_is_dynamic(vlog_value(v)))
         build_sensitivity(ctrl, vlog_value(v), set, is_comb);

      {
         const int nstmts = vlog_stmts(v);
         for (int i = 0; i < nstmts; i++)
            build_sensitivity(ctrl, vlog_stmt(v, i), set, is_comb);
      }
      break;
   case V_CASE_ITEM:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_sensitivity(ctrl, vlog_param(v, i), set, is_comb);

         const int nstmts = vlog_stmts(v);
         for (int i = 0; i < nstmts; i++)
            build_sensitivity(ctrl, vlog_stmt(v, i), set, is_comb);
      }
      break;
   case V_FUNC_DECL:
   case V_TASK_DECL:
      if (hset_contains(set, v))
         break;   // Recursive call
      else {
         hset_insert(set, v);

         // Ignore task/function ports
         const int nports = vlog_ports(v);
         for (int i = 0; i < nports; i++)
            hset_insert(set, vlog_port(v, i));
      }
      // Fall-through
   case V_SEQ_BLOCK:
   case V_FORK:
      {
         // Ignore local variables
         build_decl_sensitivity(ctrl, v, set, is_comb);

         // The process must not wait for a variable which is assigned in the
         // subroutine called to report a deferred assertion
         const bool body = is_comb
            && (vlog_kind(v) != V_FORK || vlog_subkind(v) < V_JOIN_OBSERVED);

         const int nstmts = vlog_stmts(v);
         for (int i = 0; i < nstmts; i++)
            build_sensitivity(ctrl, vlog_stmt(v, i), set, body);
      }
      break;
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (vlog_kind(v) == V_USER_FCALL && vlog_has_value(v)
          && !vlog_has_ref(vlog_value(v)) && vlog_params(v) == 0
          && (vlog_ident(v) == ident_new("size")
              || vlog_ident(v) == ident_new("num")))
         error_at(vlog_loc(v), "sorry, a process cannot wait for a change of "
                  "a dynamic array in another instance");

      if (is_comb && vlog_has_ref(v))
         build_sensitivity(ctrl, vlog_ref(v), set, is_comb);
      // Fall-through
   case V_CONCAT:
   case V_STREAM:
      {
         vlog_node_t sub = NULL;
         if (is_comb && (vlog_kind(v) == V_USER_FCALL
                         || vlog_kind(v) == V_USER_TCALL) && vlog_has_ref(v))
            sub = vlog_ref(v);

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t p = vlog_param(v, i);
            if (sub != NULL
                && vlog_subkind(vlog_port(sub, i)) == V_PORT_OUTPUT)
               build_index_sensitivity(ctrl, p, set, is_comb);
            else
               build_sensitivity(ctrl, p, set, is_comb);
         }
      }
      break;
   case V_ARRAY_METHOD:
      {
         build_sensitivity(ctrl, vlog_value(v), set, is_comb);

         if (vlog_has_left(v)) {
            build_decl_sensitivity(ctrl, v, set, is_comb);
            build_sensitivity(ctrl, vlog_left(v), set, is_comb);
         }

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_sensitivity(ctrl, vlog_param(v, i), set, is_comb);
      }
      break;
   case V_DYNAMIC_NEW:
      build_sensitivity(ctrl, vlog_left(v), set, is_comb);
      if (vlog_has_value(v))
         build_sensitivity(ctrl, vlog_value(v), set, is_comb);
      break;
   case V_METHOD_CALL:
      {
         build_sensitivity(ctrl, vlog_value(v), set, is_comb);

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_sensitivity(ctrl, vlog_param(v, i), set, is_comb);
      }
      break;
   case V_SYS_FCALL:
   case V_SYS_TCALL:
      if (vlog_is_type_query(vlog_subkind(v))) {
         // Argument is not evaluated but the size of a dynamic array is
         if (vlog_params(v) > 0 && vlog_is_dynamic(vlog_param(v, 0)))
            build_sensitivity(ctrl, vlog_param(v, 0), set, is_comb);
         break;
      }
      else if (vlog_subkind(v) == V_SYSTF_CAST && is_comb) {
         build_index_sensitivity(ctrl, vlog_param(v, 0), set, is_comb);
         build_sensitivity(ctrl, vlog_param(v, 1), set, is_comb);
      }
      else {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_sensitivity(ctrl, vlog_param(v, i), set, is_comb);
      }
      break;
   case V_INSIDE:
      {
         build_sensitivity(ctrl, vlog_value(v), set, is_comb);

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_sensitivity(ctrl, vlog_param(v, i), set, is_comb);
      }
      break;
   case V_VALUE_RANGE:
      build_sensitivity(ctrl, vlog_left(v), set, is_comb);
      build_sensitivity(ctrl, vlog_right(v), set, is_comb);
      break;
   case V_COND_EXPR:
      build_sensitivity(ctrl, vlog_value(v), set, is_comb);
      build_sensitivity(ctrl, vlog_left(v), set, is_comb);
      build_sensitivity(ctrl, vlog_right(v), set, is_comb);
      break;
   case V_FOR_LOOP:
      {
         build_sensitivity(ctrl, vlog_left(v), set, is_comb);
         ignore_loop_variables(vlog_left(v), set);
         if (vlog_has_value(v))
            build_sensitivity(ctrl, vlog_value(v), set, is_comb);
         build_sensitivity(ctrl, vlog_right(v), set, is_comb);
         const int nstmts = vlog_stmts(v);
         for (int i = 0; i < nstmts; i++)
            build_sensitivity(ctrl, vlog_stmt(v, i), set, is_comb);
      }
      break;
   case V_FOR_INIT:
      build_decl_sensitivity(ctrl, v, set, is_comb);
      // Fall-through
   case V_FOR_STEP:
      {
         const int nstmts = vlog_stmts(v);
         for (int i = 0; i < nstmts; i++)
            build_sensitivity(ctrl, vlog_stmt(v, i), set, is_comb);
      }
      break;
   case V_POSTFIX:
   case V_PREFIX:
      build_sensitivity(ctrl, vlog_target(v), set, is_comb);
      break;
   case V_EMPTY:
   case V_NULL:
   case V_WAIT:   // Only the wait fork statement
   case V_EVENT_TRIGGER:
   case V_RELEASE:
   case V_DEASSIGN:
   case V_DISABLE:
   case V_BREAK:
   case V_CONTINUE:
   case V_DPI_CALL:   // The arguments are part of the call
      break;
   case V_CAST:
   case V_VOID_CALL:
   case V_MIN_TYP_MAX:
      build_sensitivity(ctrl, vlog_value(v), set, is_comb);
      break;
   case V_RETURN:
      if (vlog_has_value(v))
         build_sensitivity(ctrl, vlog_value(v), set, is_comb);
      break;
   case V_PATTERN_EXPR:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            build_sensitivity(ctrl, vlog_right(vlog_param(v, i)), set, is_comb);
      }
      break;
   case V_ASSERT:
      {
         build_sensitivity(ctrl, vlog_value(v), set, is_comb);

         const int nconds = vlog_conds(v);
         for (int i = 0; i < nconds; i++)
            build_sensitivity(ctrl, vlog_cond(v, i), set, is_comb);
      }
      break;
   default:
      fatal_at(vlog_loc(v), "cannot handle %s in build_sensitivity",
               vlog_kind_str(vlog_kind(v)));
   }
}

static vlog_node_t simp_timing(vlog_node_t v)
{
   vlog_node_t ctrl = vlog_value(v);

   if (vlog_kind(ctrl) == V_EVENT_CONTROL && vlog_params(ctrl) == 0) {
      hset_t *set = hset_new(16);

      const int nstmts = vlog_stmts(v);
      for (int i = 0; i < nstmts; i++)
         build_sensitivity(ctrl, vlog_stmt(v, i), set, false);

      // The implicit timing control of an always_comb procedure without
      // any inputs has no statements
      if (vlog_params(ctrl) == 0 && nstmts > 0)
         warn_at(vlog_loc(v), "timing statement has no sensitivities and "
                 "so will never trigger");

      hset_free(set);
   }

   return v;
}

static bool has_final_timing(vlog_node_t v)
{
   if (vlog_kind(v) != V_SEQ_BLOCK)
      return false;

   const int nstmts = vlog_stmts(v);
   return nstmts > 0 && vlog_kind(vlog_stmt(v, nstmts - 1)) == V_TIMING;
}

static vlog_node_t simp_always(vlog_node_t v)
{
   switch (vlog_subkind(v)) {
   case V_ALWAYS_COMB:
   case V_ALWAYS_LATCH:
      {
         // Timing controls are not allowed in these procedures so if there
         // is one then it was added below
         vlog_node_t s0 = vlog_stmt(v, 0);
         if (has_final_timing(s0))
            return v;

         // See 1800-2023 section 9.2.2.2.1
         vlog_node_t ctrl = vlog_new(V_EVENT_CONTROL);
         vlog_set_loc(ctrl, vlog_loc(v));

         hset_t *set = hset_new(16);

         build_sensitivity(ctrl, s0, set, true);

         hset_free(set);

         vlog_node_t timing = vlog_new(V_TIMING);
         vlog_set_loc(timing, vlog_loc(v));
         vlog_set_value(timing, ctrl);

         vlog_node_t b = vlog_new(V_SEQ_BLOCK);
         vlog_set_loc(b, vlog_loc(v));
         vlog_add_stmt(b, s0);
         vlog_add_stmt(b, timing);

         vlog_node_t new = vlog_new(V_ALWAYS);
         vlog_set_loc(new, vlog_loc(v));
         vlog_set_subkind(new, vlog_subkind(v));
         vlog_set_ident(new, vlog_ident(v));
         vlog_add_stmt(new, b);

         return new;
      }
   default:
      return v;
   }
}

static vlog_node_t simp_enum_decl(vlog_node_t v)
{
   vlog_node_t last = NULL;
   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (!vlog_has_value(d)) {
         if (last == NULL) {
            vlog_node_t n = vlog_new(V_NUMBER);
            vlog_set_loc(n, vlog_loc(d));
            vlog_set_number(n, number_from_int(i));

            vlog_set_value(d, n);
         }
         else if (vlog_kind(last) == V_NUMBER) {
            number_t next = number_add(vlog_number(last), number_from_int(1));

            vlog_node_t n = vlog_new(V_NUMBER);
            vlog_set_loc(n, vlog_loc(d));
            vlog_set_number(n, next);

            vlog_set_value(d, n);
         }
         else {
            vlog_node_t one = vlog_new(V_NUMBER);
            vlog_set_number(one, number_from_int(1));

            vlog_node_t plus = vlog_new(V_BINARY);
            vlog_set_loc(plus, vlog_loc(d));
            vlog_set_subkind(plus, V_BINARY_PLUS);
            vlog_set_left(plus, last);
            vlog_set_right(plus, one);

            vlog_set_value(d, plus);
         }
      }

      last = vlog_value(d);
   }

   return v;
}

static vlog_node_t simp_concat(vlog_node_t v)
{
   if (vlog_params(v) != 1 || vlog_has_value(v))
      return v;

   vlog_node_t p0 = vlog_param(v, 0);
   if (vlog_kind(p0) == V_NUMBER && !vlog_is_fill(p0)
       && !number_signed(vlog_number(p0)))
      return p0;   // The result of concatenation is always unsigned

   return v;
}

static vlog_node_t simp_bit_select(vlog_node_t v)
{
   // An index of a string is the same as the getc method, see 1800-2023
   // section 6.16.3

   if (!vlog_is_string_char(v))
      return v;

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) == V_HIER_REF
       && (!vlog_has_ref(value) || is_dependent_type(vlog_get_type(value))))
      return v;

   const int nparams = vlog_params(v);

   vlog_node_t prefix = value;
   if (nparams > 1) {
      prefix = vlog_new(V_BIT_SELECT);
      vlog_set_loc(prefix, vlog_loc(v));
      vlog_set_value(prefix, value);
      for (int i = 0; i < nparams - 1; i++)
         vlog_add_param(prefix, vlog_param(v, i));
   }

   vlog_node_t call = vlog_new(V_METHOD_CALL);
   vlog_set_loc(call, vlog_loc(v));
   vlog_set_ident(call, ident_new("getc[]"));   // Not a call in the source
   vlog_set_subkind(call, V_METHOD_STRING_GETC);
   vlog_set_value(call, prefix);
   vlog_add_param(call, vlog_param(v, nparams - 1));
   return call;
}

static vlog_node_t simp_assign(vlog_node_t v)
{
   // The target of an assignment can be a streaming concatenation: put the
   // bits of the value in the order of a normal concatenation instead, see
   // 1800-2023 section 11.4.14.3

   vlog_node_t target = vlog_target(v);
   if (vlog_kind(target) == V_METHOD_CALL) {
      // One character of a string, see simp_bit_select
      assert(vlog_subkind(target) == V_METHOD_STRING_GETC);

      vlog_node_t call = vlog_new(V_METHOD_CALL);
      vlog_set_loc(call, vlog_loc(v));
      vlog_set_ident(call, ident_new("putc[]"));
      vlog_set_subkind(call, V_METHOD_STRING_PUTC);
      vlog_set_value(call, vlog_value(target));
      vlog_add_param(call, vlog_param(target, 0));
      vlog_add_param(call, vlog_value(v));

      vlog_set_target(v, vlog_value(target));
      vlog_set_value(v, call);
      return v;
   }
   else if (vlog_kind(target) != V_STREAM)
      return v;

   vlog_node_t value = vlog_new(V_STREAM);
   vlog_set_loc(value, vlog_loc(vlog_value(v)));
   vlog_add_param(value, vlog_value(v));

   if (vlog_subkind(target) == V_STREAM_LEFT)
      vlog_set_subkind(value, V_STREAM_UNPACK_LEFT);
   else
      vlog_set_subkind(value, V_STREAM_UNPACK_RIGHT);

   if (vlog_has_value(target))
      vlog_set_value(value, vlog_value(target));

   vlog_node_t concat = vlog_new(V_CONCAT);
   vlog_set_loc(concat, vlog_loc(target));

   const int nparams = vlog_params(target);
   for (int i = 0; i < nparams; i++)
      vlog_add_param(concat, vlog_param(target, i));

   vlog_set_target(v, concat);
   vlog_set_value(v, value);
   return v;
}

static void default_arg_cb(vlog_node_t v, void *context)
{
   hset_insert(context, v);
}

static bool default_arg_pred(vlog_node_t v, void *context)
{
   return hset_contains(context, v);
}

static bool default_arg_stop(vlog_node_t v, void *context)
{
   return !hset_contains(context, v);   // Declaration or type
}

static void uses_this_cb(vlog_node_t v, void *context)
{
   if (vlog_ident(v) == ident_new("this")) {
      bool *result = context;
      *result = true;
   }
}

static void call_this_cb(vlog_node_t v, void *context)
{
   if (vlog_ident(v) == ident_new("this"))
      vlog_set_ident(v, ident_new("this@call"));
}

static vlog_node_t simp_default_arg(vlog_node_t sub, int nth)
{
   vlog_node_t value = vlog_value(vlog_port(sub, nth));

   if (!(vlog_flags(sub) & VLOG_F_METHOD))
      return value;

   bool uses_this = false;
   vlog_visit_only(value, uses_this_cb, &uses_this, V_REF);

   if (!uses_this)
      return value;

   // The members in the expression are those of the object in the call and
   // not of that in the caller

   hset_t *nodes = hset_new(16);
   vlog_visit(value, default_arg_cb, nodes);

   vlog_node_t copy =
      vlog_copy_partial(value, default_arg_pred, default_arg_stop, nodes);
   vlog_visit_only(copy, call_this_cb, NULL, V_REF);

   hset_free(nodes);
   return copy;
}

static vlog_node_t simp_call_args(vlog_node_t v)
{
   if (vlog_has_value(v) && !vlog_is_virtual_ref(vlog_value(v)))
      return v;   // Hierarchical name is resolved during elaboration

   vlog_node_t sub = vlog_ref(v);

   const int nparams = vlog_params(v);
   const int nports = vlog_ports(sub);

   for (int i = 0; i < nports; i++) {
      if (i < nparams) {
         vlog_node_t p = vlog_param(v, i);
         if (vlog_kind(p) == V_EMPTY)
            vlog_set_param(v, i, simp_default_arg(sub, i));
      }
      else
         vlog_add_param(v, simp_default_arg(sub, i));
   }

   return v;
}

static void uses_locals_cb(vlog_node_t v, void *context)
{
   bool *result = context;

   if (vlog_has_ref(v)) {
      const vlog_kind_t kind = vlog_kind(vlog_ref(v));
      *result |= kind == V_LOCAL_DECL || kind == V_TF_PORT_DECL;
   }
}

static vlog_node_t simp_wait(vlog_node_t v)
{
   if (!vlog_has_value(v))
      return v;   // The wait fork statement

   if (vlog_stmts(v) > 0) {
      vlog_node_t s0 = vlog_stmt(v, 0);
      if (vlog_kind(s0) == V_TIMING && loc_eq(vlog_loc(s0), vlog_loc(v)))
         return v;   // Already simplified, see below
   }

   vlog_node_t expr = vlog_value(v);

   vlog_node_t not = vlog_new(V_UNARY);
   vlog_set_loc(not, vlog_loc(expr));
   vlog_set_subkind(not, V_UNARY_NOT);
   vlog_set_value(not, expr);

   // An unknown value is not true so the wait goes on, see 1800-2023
   // section 9.4.3

   vlog_node_t zero = vlog_new(V_NUMBER);
   vlog_set_loc(zero, vlog_loc(expr));
   vlog_set_number(zero, number_new("1'b0", NULL));

   vlog_node_t cmp = vlog_new(V_BINARY);
   vlog_set_loc(cmp, vlog_loc(expr));
   vlog_set_subkind(cmp, V_BINARY_CASE_NEQ);
   vlog_set_left(cmp, not);
   vlog_set_right(cmp, zero);

   vlog_node_t wh = vlog_new(V_WHILE);
   vlog_set_loc(wh, vlog_loc(v));
   vlog_set_value(wh, cmp);

   vlog_node_t ctrl = vlog_new(V_EVENT_CONTROL);
   vlog_set_loc(ctrl, vlog_loc(v));

   hset_t *set = hset_new(16);
   build_sensitivity(ctrl, expr, set, false);
   hset_free(set);

   vlog_node_t timing = vlog_new(V_TIMING);
   vlog_set_loc(timing, vlog_loc(v));
   vlog_set_value(timing, ctrl);
   vlog_add_stmt(wh, timing);

   const int nstmts = vlog_stmts(v);

   bool locals = false;
   vlog_visit_only(expr, uses_locals_cb, &locals, V_REF);

   if (locals || vlog_waits_for_objects(expr)) {
      // The first statement has the signals that resume the process.  A
      // local variable may be changed by another process of a fork.
      vlog_node_t w = vlog_new(V_WAIT);
      vlog_set_loc(w, vlog_loc(v));
      vlog_set_value(w, expr);
      vlog_add_stmt(w, timing);

      for (int i = 0; i < nstmts; i++)
         vlog_add_stmt(w, vlog_stmt(v, i));

      return w;
   }

   if (nstmts == 0)
      return wh;

   vlog_node_t block = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(block, vlog_loc(v));
   vlog_add_stmt(block, wh);

   for (int i = 0; i < nstmts; i++)
      vlog_add_stmt(block, vlog_stmt(v, i));

   return block;
}

static vlog_node_t capture_argument(vlog_node_t fork, vlog_node_t arg)
{
   // The arguments have the value they had when the assertion was
   // evaluated, see 1800-2023 section 16.4

   switch (vlog_kind(arg)) {
   case V_NUMBER:
   case V_STRING:
   case V_REAL:
   case V_EMPTY:
      return arg;
   default:
      break;
   }

   if (is_data_type(arg))
      return arg;

   vlog_node_t d = vlog_new(V_LOCAL_DECL);
   vlog_set_loc(d, vlog_loc(arg));
   vlog_set_ident(d, ident_uniq("arg"));
   vlog_set_flags(d, VLOG_F_AUTOMATIC);

   vlog_node_t type = vlog_type_of(arg);
   if (vlog_kind(type) == V_TYPE_DECL && vlog_ranges(type) > 0) {
      const int nranges = vlog_ranges(type);
      for (int i = 0; i < nranges; i++)
         vlog_add_range(d, vlog_range(type, i));

      type = vlog_type(type);
   }

   vlog_set_type(d, type);
   vlog_set_value(d, arg);
   vlog_add_decl(fork, d);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_loc(ref, vlog_loc(arg));
   vlog_set_ident(ref, vlog_ident(d));
   vlog_set_ref(ref, d);
   return ref;
}

static vlog_node_t capture_call(vlog_node_t fork, vlog_node_t v)
{
   const vlog_kind_t kind = vlog_kind(v);
   vlog_node_t copy = vlog_new(kind), sub = NULL;
   vlog_set_loc(copy, vlog_loc(v));

   switch (kind) {
   case V_VOID_CALL:
      vlog_set_value(copy, capture_call(fork, vlog_value(v)));
      return copy;
   case V_SYS_TCALL:
      vlog_set_ival(copy, vlog_ival(v));
      // Fall-through
   case V_SYS_FCALL:
      vlog_set_subkind(copy, vlog_subkind(v));
      break;
   case V_USER_TCALL:
      if (vlog_has_value(v))
         return v;   // Call of a task in another instance
      // Fall-through
   case V_USER_FCALL:
      if (!vlog_has_ref(v))
         return v;

      sub = vlog_ref(v);
      vlog_set_ref(copy, sub);
      break;
   default:
      return v;
   }

   vlog_set_ident(copy, vlog_ident(v));

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (sub == NULL ? !vpi_is_output_arg(vlog_ident(v), i)
          : vlog_subkind(vlog_port(sub, i)) == V_PORT_INPUT)
         p = capture_argument(fork, p);

      vlog_add_param(copy, p);
   }

   return copy;
}

static vlog_node_t loop_type(data_type_t kind, int width, const loc_t *loc)
{
   vlog_node_t left = vlog_new(V_NUMBER);
   vlog_set_loc(left, loc);
   vlog_set_number(left, number_from_int(width - 1));

   vlog_node_t right = vlog_new(V_NUMBER);
   vlog_set_loc(right, loc);
   vlog_set_number(right, number_from_int(0));

   vlog_node_t dim = vlog_new(V_DIMENSION);
   vlog_set_loc(dim, loc);
   vlog_set_subkind(dim, V_DIM_PACKED);
   vlog_set_left(dim, left);
   vlog_set_right(dim, right);

   vlog_node_t type = vlog_new(V_DATA_TYPE);
   vlog_set_loc(type, loc);
   vlog_set_subkind(type, kind);
   vlog_set_flags(type, VLOG_F_SIGNED);
   vlog_add_range(type, dim);
   return type;
}

static vlog_node_t add_loop_local(vlog_node_t block, const char *name,
                                  vlog_node_t type)
{
   const loc_t *loc = vlog_loc(block);

   vlog_node_t d = vlog_new(V_LOCAL_DECL);
   vlog_set_loc(d, loc);
   vlog_set_ident(d, ident_uniq(name));
   vlog_set_type(d, type);
   vlog_set_flags(d, VLOG_F_AUTOMATIC);

   vlog_add_decl(block, d);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_loc(ref, loc);
   vlog_set_ident(ref, vlog_ident(d));
   vlog_set_ref(ref, d);
   return ref;
}

static vlog_node_t loop_number(int value, const loc_t *loc)
{
   vlog_node_t n = vlog_new(V_NUMBER);
   vlog_set_loc(n, loc);
   vlog_set_number(n, number_from_int(value));
   return n;
}

static vlog_node_t loop_binary(vlog_binary_t op, vlog_node_t left,
                               vlog_node_t right)
{
   vlog_node_t v = vlog_new(V_BINARY);
   vlog_set_loc(v, vlog_loc(left));
   vlog_set_subkind(v, op);
   vlog_set_left(v, left);
   vlog_set_right(v, right);
   return v;
}

static void add_loop_assign(vlog_node_t block, vlog_node_t target,
                            vlog_node_t value)
{
   vlog_node_t s = vlog_new(V_BASSIGN);
   vlog_set_loc(s, vlog_loc(block));
   vlog_set_target(s, target);
   vlog_set_value(s, value);
   vlog_add_stmt(block, s);
}

static vlog_node_t loop_bound(vlog_node_t v, int nth)
{
   if (vlog_params(v) <= nth) {
      // Lowest or highest address of the memory
      vlog_node_t f = vlog_new(V_SYS_FCALL);
      vlog_set_loc(f, vlog_loc(v));
      vlog_set_ident(f, ident_new(nth == 2 ? "$low" : "$high"));
      vlog_set_subkind(f, nth == 2 ? V_SYSTF_LOW : V_SYSTF_HIGH);
      vlog_add_param(f, vlog_param(v, 1));
      return f;
   }

   // The arguments are self-determined
   vlog_node_t c = vlog_new(V_CONCAT);
   vlog_set_loc(c, vlog_loc(v));
   vlog_add_param(c, vlog_param(v, nth));
   return c;
}

static vlog_node_t loop_if(vlog_node_t test, vlog_node_t loop)
{
   // Conditional statement in the body of a loop

   vlog_node_t c = vlog_new(V_COND);
   vlog_set_loc(c, vlog_loc(loop));
   vlog_set_value(c, test);

   vlog_node_t s = vlog_new(V_IF);
   vlog_set_loc(s, vlog_loc(loop));
   vlog_add_cond(s, c);

   vlog_add_stmt(loop, s);
   return c;
}

static void add_writemem_print(vlog_node_t block, vlog_node_t v,
                               vlog_node_t file, const char *name,
                               vlog_node_t addr, vlog_node_t elem)
{
   vlog_node_t print = vlog_new(V_SYS_TCALL);
   vlog_set_loc(print, vlog_loc(v));
   vlog_set_ident(print, ident_new(name));
   vlog_set_ival(print, vlog_ival(v));
   vlog_add_param(print, file);

   if (addr != NULL) {
      vlog_node_t fmt = vlog_new(V_STRING);
      vlog_set_loc(fmt, vlog_loc(v));
      vlog_set_number(fmt, number_from_string("@%0h", 4));

      vlog_add_param(print, fmt);
      vlog_add_param(print, addr);
   }
   else
      vlog_add_param(print, elem);

   vlog_add_stmt(block, print);
}

static void add_writemem_addr(vlog_node_t block, vlog_node_t v,
                              vlog_node_t file, const char *name,
                              vlog_node_t addr, vlog_node_t next,
                              vlog_node_t step)
{
   // The address is only necessary when it does not follow the last one

   vlog_node_t c = loop_if(loop_binary(V_BINARY_LOG_NEQ, addr, next), block);
   add_writemem_print(c, v, file, name, addr, NULL);

   add_loop_assign(block, next, loop_binary(V_BINARY_PLUS, addr, step));
}

static vlog_node_t simp_writemem(vlog_node_t v, bool hex)
{
   // Write the elements with $fdisplay.  The file has addresses only for
   // the gaps in an associative array, see 1800-2023 section 21.5.3.

   const loc_t *loc = vlog_loc(v);
   vlog_node_t mem = vlog_param(v, 1);
   const int nparams = vlog_params(v);

   vlog_node_t assoc = vlog_assoc_dim(mem);
   if (nparams < 4 && assoc != NULL && !vlog_has_type(assoc))
      return v;   // The addresses are not known

   vlog_node_t b = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(b, loc);

   vlog_node_t type = loop_type(DT_LONGINT, 64, loc);
   vlog_node_t addr = add_loop_local(b, "addr", type);
   vlog_node_t last = add_loop_local(b, "last", type);
   vlog_node_t step = add_loop_local(b, "step", type);
   vlog_node_t file = add_loop_local(b, "file", loop_type(DT_INT, 32, loc));

   vlog_node_t elem = vlog_new(V_BIT_SELECT);
   vlog_set_loc(elem, vlog_loc(mem));
   vlog_set_value(elem, mem);
   vlog_add_param(elem, addr);

   if (vlog_get_type(elem) == NULL)
      return v;   // More than one dimension

   vlog_node_t mode = vlog_new(V_STRING);
   vlog_set_loc(mode, loc);
   vlog_set_number(mode, number_from_string("w", 1));

   vlog_node_t open = vlog_new(V_SYS_FCALL);
   vlog_set_loc(open, loc);
   vlog_set_ident(open, ident_new("$fopen"));
   vlog_add_param(open, vlog_param(v, 0));
   vlog_add_param(open, mode);

   vlog_node_t one = loop_number(1, loc);

   add_loop_assign(b, file, open);

   if (assoc == NULL || nparams > 2)
      add_loop_assign(b, addr, loop_bound(v, 2));

   if (assoc == NULL || nparams > 3)
      add_loop_assign(b, last, loop_bound(v, 3));

   // The addresses go down if the first is the highest
   vlog_node_t dir = one;
   if (nparams >= 4) {
      dir = vlog_new(V_COND_EXPR);
      vlog_set_loc(dir, loc);
      vlog_set_value(dir, loop_binary(V_BINARY_LT, last, addr));
      vlog_set_left(dir, loop_number(-1, loc));
      vlog_set_right(dir, one);
   }
   add_loop_assign(b, step, dir);

   const char *print = hex ? "$fdisplayh" : "$fdisplayb";

   vlog_node_t expect = NULL;
   if (assoc != NULL) {
      expect = add_loop_local(b, "expect", type);
      add_loop_assign(b, expect, nparams > 2 ? addr : loop_number(0, loc));
   }

   if (assoc != NULL && nparams < 4) {
      vlog_node_t loop = vlog_new(V_FOREACH);
      vlog_set_loc(loop, loc);
      vlog_set_value(loop, mem);

      vlog_node_t key = add_loop_local(loop, "key", vlog_type(assoc));

      vlog_node_t next = vlog_new(V_BIT_SELECT);
      vlog_set_loc(next, vlog_loc(mem));
      vlog_set_value(next, mem);
      vlog_add_param(next, key);

      vlog_node_t body = loop;
      if (nparams > 2)
         body = loop_if(loop_binary(V_BINARY_GEQ, key, addr), loop);

      add_writemem_addr(body, v, file, print, key, expect, step);
      add_writemem_print(body, v, file, print, NULL, next);
      vlog_add_stmt(b, loop);
   }
   else {
      vlog_node_t loop = vlog_new(V_WHILE);
      vlog_set_loc(loop, loc);
      vlog_set_value(loop, loop_binary(V_BINARY_LOG_NEQ, addr,
                                       loop_binary(V_BINARY_PLUS, last,
                                                   step)));

      vlog_node_t body = loop;
      if (assoc != NULL) {
         vlog_node_t exists = vlog_new(V_ARRAY_METHOD);
         vlog_set_loc(exists, loc);
         vlog_set_ident(exists, ident_new("exists"));
         vlog_set_subkind(exists, V_METHOD_ASSOC_EXISTS);
         vlog_set_value(exists, mem);
         vlog_add_param(exists, addr);

         body = loop_if(exists, loop);
         add_writemem_addr(body, v, file, print, addr, expect, step);
      }

      add_writemem_print(body, v, file, print, NULL, elem);

      add_loop_assign(loop, addr, loop_binary(V_BINARY_PLUS, addr, step));
      vlog_add_stmt(b, loop);
   }

   vlog_node_t close = vlog_new(V_SYS_TCALL);
   vlog_set_loc(close, loc);
   vlog_set_ident(close, ident_new("$fclose"));
   vlog_set_ival(close, vlog_ival(v));
   vlog_add_param(close, file);
   vlog_add_stmt(b, close);
   return b;
}

vlog_node_t vlog_simp_readmem(vlog_node_t v)
{
   // The elements of an associative or dynamic array and of an array which
   // is a local variable are not signals so are loaded from the file or
   // written one at a time by a loop

   if (vlog_kind(v) != V_SYS_TCALL || vlog_params(v) < 2)
      return v;

   ident_t name = vlog_ident(v);
   const bool write = icmp(name, "$writememh") || icmp(name, "$writememb");
   const bool hex = icmp(name, "$readmemh") || icmp(name, "$writememh");
   if (!hex && !write && !icmp(name, "$readmemb"))
      return v;

   vlog_node_t mem = vlog_param(v, 1);
   if (vlog_kind(mem) == V_HIER_REF && !vlog_has_ref(mem))
      return v;   // Done when this is known

   const bool dynamic = vlog_is_dynamic(mem);

   if (!dynamic && (vlog_kind(mem) != V_REF
                    || vlog_kind(vlog_ref(mem)) != V_LOCAL_DECL
                    || vlog_unpacked_dims(mem) != 1))
      return v;
   else if (vlog_dimensions(vlog_ref(mem)) == 0)
      return v;

   if (write)
      return simp_writemem(v, hex);

   const loc_t *loc = vlog_loc(v);

   vlog_node_t b = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(b, loc);

   vlog_node_t addr =
      add_loop_local(b, "addr", loop_type(DT_LONGINT, 64, loc));

   vlog_node_t elem = vlog_new(V_BIT_SELECT);
   vlog_set_loc(elem, vlog_loc(mem));
   vlog_set_value(elem, mem);
   vlog_add_param(elem, addr);

   vlog_node_t type = vlog_get_type(elem);
   if (type == NULL)
      return v;   // More than one dimension

   vlog_node_t data = add_loop_local(b, "data", type);
   vlog_node_t handle = add_loop_local(b, "handle", loop_type(DT_INT, 32, loc));

   vlog_node_t open = vlog_new(V_SYS_FCALL);
   vlog_set_loc(open, loc);
   vlog_set_ident(open, ident_new(hex ? "$nvc_openmemh" : "$nvc_openmemb"));
   vlog_add_param(open, vlog_param(v, 0));

   const int nparams = dynamic ? vlog_params(v) : 4;
   for (int i = 2; i < nparams; i++)
      vlog_add_param(open, loop_bound(v, i));

   vlog_node_t init = vlog_new(V_BASSIGN);
   vlog_set_loc(init, loc);
   vlog_set_target(init, handle);
   vlog_set_value(init, open);
   vlog_add_stmt(b, init);

   vlog_node_t next = vlog_new(V_SYS_FCALL);
   vlog_set_loc(next, loc);
   vlog_set_ident(next, ident_new("$nvc_nextmem"));
   vlog_add_param(next, handle);
   vlog_add_param(next, addr);
   vlog_add_param(next, data);

   vlog_node_t loop = vlog_new(V_WHILE);
   vlog_set_loc(loop, loc);
   vlog_set_value(loop, next);

   vlog_node_t store = vlog_new(V_BASSIGN);
   vlog_set_loc(store, loc);
   vlog_set_target(store, elem);
   vlog_set_value(store, data);
   vlog_add_stmt(loop, store);

   vlog_add_stmt(b, loop);
   return b;
}

static vlog_node_t simp_cast_call(vlog_node_t v)
{
   // The task has an error where the function returns zero, see 1800-2023
   // section 6.24.2

   if (vlog_subkind(v) != V_SYSTF_CAST)
      return v;

   vlog_node_t call = vlog_new(V_SYS_FCALL);
   vlog_set_loc(call, vlog_loc(v));
   vlog_set_ident(call, vlog_ident(v));
   vlog_set_subkind(call, V_SYSTF_CAST);
   vlog_add_param(call, vlog_param(v, 0));
   vlog_add_param(call, vlog_param(v, 1));

   static const char enum_text[] =
      "$cast failed as the value is not a member of the enumeration";
   static const char class_text[] =
      "$cast failed as the object is not of the class of the target";

   vlog_node_t type = vlog_value_type(vlog_param(v, 0));
   const bool is_object = type != NULL && vlog_kind(type) == V_CLASS_DECL;
   const char *text = is_object ? class_text : enum_text;

   vlog_node_t msg = vlog_new(V_STRING);
   vlog_set_loc(msg, vlog_loc(v));
   vlog_set_number(msg, number_from_string(text, strlen(text)));

   vlog_node_t fail = vlog_new(V_SYS_TCALL);
   vlog_set_loc(fail, vlog_loc(v));
   vlog_set_ident(fail, ident_new("$error"));
   vlog_set_ival(fail, vlog_ival(v));
   vlog_add_param(fail, msg);

   vlog_node_t c0 = vlog_new(V_COND);
   vlog_set_loc(c0, vlog_loc(v));
   vlog_set_value(c0, call);

   vlog_node_t c1 = vlog_new(V_COND);
   vlog_set_loc(c1, vlog_loc(v));
   vlog_add_stmt(c1, fail);

   vlog_node_t new = vlog_new(V_IF);
   vlog_set_loc(new, vlog_loc(v));
   vlog_add_cond(new, c0);
   vlog_add_cond(new, c1);
   return new;
}

static vlog_node_t simp_assert(vlog_node_t v)
{
   // The report of a deferred assertion is a process which the kernel
   // terminates if the assertion is evaluated again in the same time step

   vlog_join_kind_t join;
   switch (vlog_subkind(v)) {
   case V_ASSERT_OBSERVED: join = V_JOIN_OBSERVED; break;
   case V_ASSERT_FINAL: join = V_JOIN_FINAL; break;
   default: return v;
   }

   vlog_node_t new = vlog_new(V_ASSERT);
   vlog_set_loc(new, vlog_loc(v));
   vlog_set_subkind(new, V_ASSERT_IMMEDIATE);
   vlog_set_value(new, vlog_value(v));
   if (vlog_has_ident(v))
      vlog_set_ident(new, vlog_ident(v));

   const int nconds = vlog_conds(v);
   for (int i = 0; i < 2; i++) {
      vlog_node_t c = vlog_new(V_COND);
      vlog_set_loc(c, vlog_loc(v));
      vlog_add_cond(new, c);

      vlog_node_t fork = vlog_new(V_FORK);
      vlog_set_loc(fork, vlog_loc(v));
      vlog_set_subkind(fork, join);

      if (i < nconds) {
         vlog_node_t old = vlog_cond(v, i);
         if (vlog_stmts(old) == 0)
            continue;

         vlog_add_stmt(fork, capture_call(fork, vlog_stmt(old, 0)));
      }
      else if (i == 1) {
         // Has the default message
         vlog_node_t zero = vlog_new(V_NUMBER);
         vlog_set_loc(zero, vlog_loc(v));
         vlog_set_number(zero, number_from_int(0));

         vlog_node_t fail = vlog_new(V_ASSERT);
         vlog_set_loc(fail, vlog_loc(v));
         vlog_set_subkind(fail, V_ASSERT_IMMEDIATE);
         vlog_set_value(fail, zero);

         vlog_add_stmt(fork, fail);
      }
      else
         continue;

      vlog_add_stmt(c, fork);
   }

   return new;
}

static void find_locals_cb(vlog_node_t v, void *context)
{
   bool *result = context;

   if (!vlog_has_ref(v))
      return;

   switch (vlog_kind(vlog_ref(v))) {
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
      *result = true;
      break;
   default:
      break;
   }
}

static bool is_static_target(vlog_node_t v)
{
   if (vlog_kind(v) == V_CONCAT) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         if (!is_static_target(vlog_param(v, i)))
            return false;
      }

      return true;
   }

   return vlog_longest_static_prefix(v) == v;
}

static vlog_node_t simp_force(vlog_node_t v, simp_ctx_t *ctx)
{
   // The target follows the value of the expression until it is released,
   // see 1800-2023 section 10.6.  Add a process which is sensitive to the
   // expression and has the same number as the statement: this has an
   // effect only if the statement was the last one to force the target.

   if (vlog_kind(v) == V_FORCE && vlog_ival(v) != 0)
      return v;   // Already done

   vlog_node_t target = vlog_target(v), value = vlog_value(v);

   bool have_locals = false;
   vlog_visit_only(target, find_locals_cb, &have_locals, V_REF);
   vlog_visit_only(value, find_locals_cb, &have_locals, V_REF);

   if (have_locals || ctx->in_class > 0 || ctx->scopes.count == 0
       || !is_static_target(target))
      return v;

   vlog_node_t ctrl = vlog_new(V_EVENT_CONTROL);
   vlog_set_loc(ctrl, vlog_loc(v));

   hset_t *set = hset_new(16);
   build_sensitivity(ctrl, value, set, false);
   hset_free(set);

   if (vlog_params(ctrl) == 0)
      return v;

   int site = ++(ctx->nforces);
   ident_t name = ident_sprintf("force#%d", site);

   if (vlog_kind(v) == V_ASSIGN)
      site |= FORCE_SITE_ASSIGN;

   vlog_node_t stmts[2];
   for (int i = 0; i < 2; i++) {
      stmts[i] = vlog_new(V_FORCE);
      vlog_set_loc(stmts[i], vlog_loc(v));
      vlog_set_target(stmts[i], target);
      vlog_set_value(stmts[i], value);
      vlog_set_ival(stmts[i], i == 0 ? site : -site);
   }

   vlog_node_t timing = vlog_new(V_TIMING);
   vlog_set_loc(timing, vlog_loc(v));
   vlog_set_value(timing, ctrl);
   vlog_add_stmt(timing, stmts[1]);

   vlog_node_t always = vlog_new(V_ALWAYS);
   vlog_set_loc(always, vlog_loc(v));
   vlog_set_subkind(always, V_ALWAYS_PLAIN);
   vlog_set_ident(always, name);
   vlog_add_stmt(always, timing);

   APUSH(ctx->pending, always);

   return stmts[0];
}

static void calls_task_cb(vlog_node_t v, void *context)
{
   bool *result = context;
   *result |= !vlog_has_ref(v) || vlog_kind(vlog_ref(v)) == V_TASK_DECL;
}

static bool can_be_disabled(vlog_node_t v)
{
   // No other process can be inside a block that does not wait for
   // anything but a task called by it may contain the disable statement

   if (vlog_may_suspend(v))
      return true;

   bool calls_task = false;
   vlog_visit_only(v, calls_task_cb, &calls_task, V_USER_TCALL);
   return calls_task;
}

static vlog_node_t simp_block(vlog_node_t v)
{
   // A block which is disabled from outside runs in a process of its own
   // that can be terminated, see 1800-2023 section 9.6.2.  The processes
   // started by a fork are identified by its own number.

   const int64_t number = vlog_ival(v);
   if (number == 0 || !vlog_has_ident(v) || vlog_kind(v) == V_FORK)
      return v;
   else if (!can_be_disabled(v))
      return v;

   vlog_set_ival(v, 0);

   vlog_node_t f = vlog_new(V_FORK);
   vlog_set_loc(f, vlog_loc(v));
   vlog_set_subkind(f, V_JOIN_ALL);
   vlog_set_ival(f, number);
   vlog_add_stmt(f, v);
   return f;
}

static vlog_node_t simp_task_decl(vlog_node_t v)
{
   // The same for all statements of a task

   const int64_t number = vlog_ival(v);
   if (number == 0 || vlog_stmts(v) == 0 || !can_be_disabled(v))
      return v;

   vlog_node_t b = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(b, vlog_loc(v));

   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++)
      vlog_add_stmt(b, vlog_stmt(v, i));

   vlog_node_t f = vlog_new(V_FORK);
   vlog_set_loc(f, vlog_loc(v));
   vlog_set_subkind(f, V_JOIN_ALL);
   vlog_set_ival(f, number);
   vlog_add_stmt(f, b);

   vlog_set_ival(v, 0);
   vlog_trim_stmts(v);
   vlog_add_stmt(v, f);
   return v;
}

typedef struct {
   vlog_node_t from;
   vlog_node_t to;
} replace_ref_t;

static void replace_ref_cb(vlog_node_t v, void *context)
{
   const replace_ref_t *r = context;
   if (vlog_has_ref(v) && vlog_ref(v) == r->from)
      vlog_set_ref(v, r->to);
}

static vlog_node_t simp_path_variable(vlog_node_t mod, vlog_node_t port)
{
   // The delay of a path to an output variable is the delay of a new net
   // which is connected to the port in place of the variable

   vlog_node_t var = vlog_ref(port);

   replace_ref_t r = { .from = port, .to = var };
   vlog_visit_only(mod, replace_ref_cb, &r, V_REF);

   vlog_node_t net = vlog_new(V_NET_DECL);
   vlog_set_loc(net, vlog_loc(var));
   vlog_set_ident(net, vlog_ident(var));
   vlog_set_subkind(net, V_NET_WIRE);
   vlog_set_type(net, vlog_type(var));

   const int nports = vlog_ports(mod);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(mod, i);
      if (vlog_has_ref(p) && vlog_ref(p) == var)
         vlog_set_ref(p, port);
   }

   vlog_set_ident(var, ident_prefix(vlog_ident(var), ident_new("reg"), '$'));
   vlog_set_ref(port, net);
   vlog_add_decl(mod, net);

   vlog_node_t target = vlog_new(V_REF);
   vlog_set_loc(target, vlog_loc(var));
   vlog_set_ident(target, vlog_ident(net));
   vlog_set_ref(target, net);

   vlog_node_t value = vlog_new(V_REF);
   vlog_set_loc(value, vlog_loc(var));
   vlog_set_ident(value, vlog_ident(var));
   vlog_set_ref(value, var);

   vlog_node_t a = vlog_new(V_ASSIGN);
   vlog_set_loc(a, vlog_loc(var));
   vlog_set_ident(a, ident_prefix(vlog_ident(net), ident_new("path"), '#'));
   vlog_set_target(a, target);
   vlog_set_value(a, value);
   vlog_add_stmt(mod, a);

   return net;
}

static void simp_path_decl(vlog_node_t mod, vlog_node_t path)
{
   // Save the module path in the nets at the end of it: see
   // vlog_lower_path_drive

   const int nstmts = vlog_stmts(path);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t term = vlog_stmt(path, i);
      while (vlog_kind(term) == V_BIT_SELECT
             || vlog_kind(term) == V_PART_SELECT)
         term = vlog_value(term);

      if (vlog_kind(term) != V_REF || !vlog_has_ref(term))
         continue;

      vlog_node_t d = vlog_ref(term);
      if (vlog_kind(d) == V_PORT_DECL) {
         if (!vlog_has_ref(d))
            continue;

         vlog_node_t port = d;
         d = vlog_ref(port);

         if (vlog_kind(d) == V_VAR_DECL && vlog_ranges(d) == 0
             && !vlog_is_real(d) && vlog_subkind(port) == V_PORT_OUTPUT)
            d = simp_path_variable(mod, port);
      }
      else if (vlog_kind(d) == V_VAR_DECL) {
         // The name in a declaration like "output q; reg q;"
         const int nports = vlog_ports(mod);
         for (int j = 0; j < nports; j++) {
            vlog_node_t p = vlog_port(mod, j);
            if (vlog_kind(p) != V_REF || !vlog_has_ref(p))
               continue;

            vlog_node_t port = vlog_ref(p);
            if (vlog_kind(port) == V_PORT_DECL && vlog_has_ref(port)
                && vlog_ident(port) == vlog_ident(term)) {
               if (vlog_ref(port) == d && vlog_ranges(d) == 0
                   && !vlog_is_real(d))
                  d = simp_path_variable(mod, port);
               else
                  d = vlog_ref(port);   // Second path to the same port
               break;
            }
         }
      }

      if (vlog_kind(d) != V_NET_DECL)
         continue;

      vlog_set_ref(term, d);

      if (vlog_has_value(d)) {
         // The driver must have the delay of the path
         vlog_node_t target = vlog_new(V_REF);
         vlog_set_loc(target, vlog_loc(d));
         vlog_set_ident(target, vlog_ident(d));
         vlog_set_ref(target, d);

         vlog_node_t a = vlog_new(V_ASSIGN);
         vlog_set_loc(a, vlog_loc(d));
         vlog_set_ident(a, ident_prefix(vlog_ident(d), ident_new("path"),
                                        '#'));
         vlog_set_target(a, target);
         vlog_set_value(a, vlog_value(d));
         vlog_add_stmt(mod, a);

         vlog_set_value(d, NULL);
      }

      if (!vlog_has_delay(d)) {
         vlog_node_t delay = vlog_new(V_PATH_DELAY);
         vlog_set_loc(delay, vlog_loc(path));
         vlog_set_delay(d, delay);
      }

      vlog_add_param(vlog_delay(d), path);
   }
}

static void simp_specify(vlog_node_t mod)
{
   int nstmts = vlog_stmts(mod);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(mod, i);
      if (vlog_kind(s) != V_SPECIFY)
         continue;

      const int nitems = vlog_stmts(s);
      for (int j = 0; j < nitems; j++) {
         vlog_node_t path = vlog_stmt(s, j);
         if (vlog_kind(path) == V_PATH_DECL)
            simp_path_decl(mod, path);
      }
   }
}

typedef struct {
   ident_t name;
   bool    found;
} find_inst_t;

static void find_inst_cb(vlog_node_t v, void *context)
{
   find_inst_t *fi = context;

   switch (vlog_kind(v)) {
   case V_MOD_INST:
   case V_GEN_BLOCK:
      fi->found |= vlog_ident(v) == fi->name;
      break;
   default:
      break;
   }
}

static void find_child_object_cb(vlog_node_t v, void *context)
{
   // Does an expression have the name of an object inside an instance?

   if (vlog_kind(v) != V_HIER_REF)
      return;
   else if (vlog_is_instance_value(v) || vlog_is_virtual_ref(v)) {
      *(vlog_node_t *)context = NULL;
      return;
   }
   else if (vlog_has_ref(v)) {
      switch (vlog_kind(vlog_ref(v))) {
      case V_VAR_DECL:
      case V_NET_DECL:
      case V_PORT_DECL:
         break;
      default:
         return;
      }
   }

   vlog_node_t base = vlog_value(v);
   while (vlog_kind(base) != V_MOD_REF || vlog_has_value(base)) {
      switch (vlog_kind(base)) {
      case V_MOD_REF:
      case V_BIT_SELECT:
         base = vlog_value(base);
         break;
      default:
         return;
      }
   }

   vlog_node_t *mod = context;
   if (*mod == NULL)
      return;

   find_inst_t fi = { .name = vlog_ident(base) };
   vlog_visit(*mod, find_inst_cb, &fi);

   if (fi.found)
      *mod = NULL;
}

static void find_pending_cb(vlog_node_t v, void *context)
{
   // Does an expression depend on a virtual interface or an object which is
   // also assigned at the start of the simulation?

   simp_ctx_t *ctx = context;

   if (ctx->late || !vlog_has_ref(v) || vlog_kind(vlog_ref(v)) != V_VAR_DECL)
      return;

   for (int i = 0; i < ctx->pending.count && !ctx->late; i++) {
      vlog_node_t p = ctx->pending.items[i];
      ctx->late = vlog_is_virtual_init(p)
         && vlog_ref(vlog_target(vlog_stmt(p, 0))) == vlog_ref(v);
   }
}

static vlog_node_t simp_var_decl(vlog_node_t v, simp_ctx_t *ctx)
{
   // The instances inside a module do not exist when its variables are
   // created: assign an initial value which depends on one of them at the
   // start of the simulation

   if (!vlog_has_value(v) || ctx->in_class > 0
       || vlog_kind(ctx->mod) == V_PACKAGE)
      return v;

   vlog_node_t mod = ctx->mod;
   vlog_visit(vlog_value(v), find_child_object_cb, &mod);

   ctx->late = false;
   if (mod != NULL && ctx->pending.count > 0)
      vlog_visit_only(vlog_value(v), find_pending_cb, ctx, V_REF);

   if (mod != NULL && !ctx->late)
      return v;

   const loc_t *loc = vlog_loc(v);

   vlog_node_t target = vlog_new(V_REF);
   vlog_set_loc(target, loc);
   vlog_set_ident(target, vlog_ident(v));
   vlog_set_ref(target, v);

   vlog_node_t a = vlog_new(V_BASSIGN);
   vlog_set_loc(a, loc);
   vlog_set_target(a, target);
   vlog_set_value(a, vlog_value(v));

   vlog_node_t p = vlog_new(V_INITIAL);
   vlog_set_loc(p, loc);
   vlog_set_ident(p, ident_prefix(vlog_ident(v), ident_new("init"), '#'));
   vlog_add_stmt(p, a);

   vlog_set_value(v, NULL);

   APUSH(ctx->pending, p);
   return v;
}

static vlog_node_t simp_scope(vlog_node_t v, simp_ctx_t *ctx)
{
   const unsigned first = APOP(ctx->scopes);
   for (int i = first; i < ctx->pending.count; i++)
      vlog_add_stmt(v, ctx->pending.items[i]);

   ctx->pending.count = first;

   if (vlog_kind(v) == V_MODULE)
      simp_specify(v);

   return v;
}

static void vlog_simp_pre_cb(vlog_node_t v, void *context)
{
   simp_ctx_t *ctx = context;

   switch (vlog_kind(v)) {
   case V_CLASS_DECL:
      ctx->in_class++;
      break;
   case V_GEN_BLOCK:
   case V_MODULE:
   case V_PROGRAM:
      APUSH(ctx->scopes, ctx->pending.count);
      break;
   default:
      break;
   }
}

static vlog_node_t vlog_simp_cb(vlog_node_t v, void *context)
{
   simp_ctx_t *ctx = context;

   switch (vlog_kind(v)) {
   case V_NET_DECL:
      return simp_net_decl(v, ctx->mod);
   case V_PORT_DECL:
      return simp_port_decl(v, ctx->mod);
   case V_VAR_DECL:
      return simp_var_decl(v, ctx);
   case V_CLASS_DECL:
      ctx->in_class--;
      return v;
   case V_FORCE:
      return simp_force(v, ctx);
   case V_GEN_BLOCK:
   case V_MODULE:
   case V_PROGRAM:
      return simp_scope(v, ctx);
   case V_SEQ_BLOCK:
   case V_FORK:
      return simp_block(v);
   case V_TASK_DECL:
      return simp_task_decl(v);
   case V_TIMING:
      return simp_timing(v);
   case V_ALWAYS:
      return simp_always(v);
   case V_ENUM_DECL:
      return simp_enum_decl(v);
   case V_CONCAT:
      return simp_concat(v);
   case V_WAIT:
      return simp_wait(v);
   case V_ASSERT:
      return simp_assert(v);
   case V_SYS_TCALL:
      return vlog_simp_readmem(simp_cast_call(v));
   case V_BIT_SELECT:
      return simp_bit_select(v);
   case V_BASSIGN:
   case V_NBASSIGN:
      return simp_assign(v);
   case V_ASSIGN:
      if (vlog_has_ident(v))
         return simp_assign(v);
      else
         return simp_force(v, ctx);   // Legacy procedural assign
   case V_USER_FCALL:
   case V_USER_TCALL:
      return simp_call_args(v);
   case V_NESTED:
      vlog_simp(vlog_ref(v));
      return v;
   default:
      return v;
   }
}

void vlog_simp(vlog_node_t mod)
{
   if (vlog_has_type_params(mod))
      return;   // Simplified when the types are known

   simp_ctx_t ctx = { .mod = mod };
   vlog_rewrite(mod, vlog_simp_pre_cb, vlog_simp_cb, &ctx);

   ACLEAR(ctx.pending);
   ACLEAR(ctx.scopes);
}
