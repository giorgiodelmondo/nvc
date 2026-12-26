//
//  Copyright (C) 2026 Nick Gasson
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
#include "vlog/vlog-node.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

// Checks the restrictions on the number of processes and continuous
// assignments that can write to a variable, see 1800-2023 sections 6.5
// and 9.2.2.2

typedef enum {
   DRIVER_ONCE,      // Initial or final procedure
   DRIVER_ALWAYS,
   DRIVER_COMB,
   DRIVER_LATCH,
   DRIVER_FF,
   DRIVER_ASSIGN,
   DRIVER_PORT,
} driver_kind_t;

typedef struct {
   vlog_node_t   where;
   vlog_node_t   process;
   driver_kind_t kind;
   int           next;
   int64_t       low;
   int64_t       high;
} driver_t;

typedef struct _vlog_drivers {
   A(driver_t)    drivers;
   hash_t        *map;       // Declaration to index of last driver plus one
   hset_t        *reported;
   hset_t        *subrs;
   mir_context_t *mir;
   jit_t         *jit;
   vlog_node_t    process;
   driver_kind_t  kind;
} vlog_drivers_t;

typedef enum {
   PREFIX_UNKNOWN,
   PREFIX_WHOLE,      // All the selects are constant
   PREFIX_PARTIAL,    // Stopped at a select that is not constant
} prefix_t;

static bool constant_offset(vlog_drivers_t *vd, vlog_node_t dim,
                            vlog_node_t index, int64_t *offset)
{
   // Distance of the element from the right hand end of the dimension

   int64_t value;
   if (!vlog_fold_value(index, vd->mir, vd->jit, &value))
      return false;

   if (dim == NULL)
      *offset = value;
   else {
      int64_t left, right;
      if (!vlog_bounds(dim, &left, &right))
         return false;

      *offset = left <= right ? right - value : value - right;
   }

   return true;
}

static prefix_t driven_bits(vlog_drivers_t *vd, vlog_node_t v,
                            vlog_node_t *decl, int64_t *low, int64_t *high)
{
   // Calculate the range of bits covered by the longest static prefix

   switch (vlog_kind(v)) {
   case V_REF:
      {
         if (!vlog_has_ref(v))
            return PREFIX_UNKNOWN;

         vlog_node_t d = vlog_ref(v);
         if (vlog_kind(d) == V_PORT_DECL && vlog_has_ref(d))
            d = vlog_ref(d);

         if (vlog_kind(d) != V_VAR_DECL)
            return PREFIX_UNKNOWN;

         const int64_t bits = vlog_bits(d);

         *decl = d;
         *low  = 0;
         *high = bits > 0 ? bits : INT64_MAX;
         return PREFIX_WHOLE;
      }

   case V_MEMBER_REF:
      {
         vlog_node_t value = vlog_value(v);
         const prefix_t prefix = driven_bits(vd, value, decl, low, high);
         if (prefix != PREFIX_WHOLE || !vlog_has_ref(v))
            return prefix;

         vlog_node_t type = vlog_get_type(value), member = vlog_ref(v);
         if (type == NULL)
            return PREFIX_PARTIAL;

         switch (vlog_kind(type)) {
         case V_STRUCT_DECL:
            for (int i = vlog_decls(type) - 1; i >= 0; i--) {
               vlog_node_t d = vlog_decl(type, i);
               if (d == member)
                  break;

               *low += vlog_bits(d);
            }
            // Fall-through
         case V_UNION_DECL:
            *high = *low + vlog_bits(member);
            return PREFIX_WHOLE;
         default:
            return PREFIX_PARTIAL;
         }
      }

   case V_BIT_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         const prefix_t prefix = driven_bits(vd, value, decl, low, high);
         if (prefix != PREFIX_WHOLE || *high == INT64_MAX)
            return prefix;

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t dim = vlog_get_dim(value, i);
            const int64_t bits = *high - *low;
            const int64_t size = dim == NULL ? bits : vlog_size(dim);
            if (size <= 0)
               return PREFIX_UNKNOWN;

            int64_t offset;
            if (!constant_offset(vd, dim, vlog_param(v, i), &offset))
               return PREFIX_PARTIAL;
            else if (offset < 0 || offset >= size)
               return PREFIX_UNKNOWN;   // Out of range so has no effect

            *low += offset * (bits / size);
            *high = *low + bits / size;
         }

         return PREFIX_WHOLE;
      }

   case V_PART_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         const prefix_t prefix = driven_bits(vd, value, decl, low, high);
         if (prefix != PREFIX_WHOLE || *high == INT64_MAX)
            return prefix;

         vlog_node_t dim = vlog_get_dim(value, 0);
         const int64_t bits = *high - *low;
         const int64_t size = dim == NULL ? bits : vlog_size(dim);
         if (size <= 0)
            return PREFIX_UNKNOWN;

         int64_t first, last, width;
         if (!constant_offset(vd, dim, vlog_left(v), &first))
            return PREFIX_PARTIAL;

         const bool up = dim != NULL && vlog_is_up(dim);

         switch (vlog_subkind(v)) {
         case V_RANGE_CONST:
            if (!constant_offset(vd, dim, vlog_right(v), &last))
               return PREFIX_PARTIAL;
            break;
         case V_RANGE_POS:
         case V_RANGE_NEG:
            if (!vlog_get_const(vlog_right(v), &width))
               return PREFIX_PARTIAL;
            else if ((vlog_subkind(v) == V_RANGE_POS) == up)
               last = first - width + 1;
            else
               last = first + width - 1;
            break;
         default:
            return PREFIX_UNKNOWN;
         }

         const int64_t right = MAX(MIN(first, last), 0);
         const int64_t left = MIN(MAX(first, last), size - 1);
         if (left < right)
            return PREFIX_UNKNOWN;

         *high = *low + (left + 1) * (bits / size);
         *low += right * (bits / size);
         return PREFIX_WHOLE;
      }

   default:
      return PREFIX_UNKNOWN;
   }
}

static const char *driver_kind_str(driver_kind_t kind)
{
   static const char *text[] = {
      [DRIVER_ONCE]   = "an initial or final procedure",
      [DRIVER_ALWAYS] = "an always procedure",
      [DRIVER_COMB]   = "an always_comb procedure",
      [DRIVER_LATCH]  = "an always_latch procedure",
      [DRIVER_FF]     = "an always_ff procedure",
      [DRIVER_ASSIGN] = "a continuous assignment",
      [DRIVER_PORT]   = "an output port",
   };
   return text[kind];
}

static bool can_share_variable(driver_kind_t a, driver_kind_t b)
{
   return a <= DRIVER_ALWAYS && b <= DRIVER_ALWAYS;
}

static void check_driver(vlog_drivers_t *vd, vlog_node_t decl,
                         const driver_t *new)
{
   for (int i = (intptr_t)hash_get(vd->map, decl); i > 0; ) {
      const driver_t *old = AREF(vd->drivers, i - 1);
      i = old->next;

      if (old->process == new->process)
         continue;
      else if (can_share_variable(old->kind, new->kind))
         continue;
      else if (new->low >= old->high || old->low >= new->high)
         continue;

      // Name the driver with the stronger restriction first
      const driver_t *a = new->kind > old->kind ? new : old;
      const driver_t *b = a == new ? old : new;

      // Many designs initialise registers with an initial procedure
      const bool is_init = b->kind == DRIVER_ONCE && a->kind < DRIVER_ASSIGN;

      diag_t *d = diag_new(is_init ? DIAG_WARN : DIAG_ERROR,
                           vlog_loc(b->where));
      diag_printf(d, "variable %pQ is driven by %s and cannot also be "
                  "driven by %s", vlog_ident(decl), driver_kind_str(a->kind),
                  a->kind == b->kind ? "another"
                  : driver_kind_str(b->kind));
      diag_hint(d, vlog_loc(a->where), "driven by %s here",
                driver_kind_str(a->kind));
      diag_hint(d, vlog_loc(b->where), "also driven here");
      diag_emit(d);

      hset_insert(vd->reported, decl);
      break;
   }
}

static void add_driver(vlog_drivers_t *vd, vlog_node_t target,
                       vlog_node_t where)
{
   if (vlog_kind(target) == V_CONCAT) {
      const int nparams = vlog_params(target);
      for (int i = 0; i < nparams; i++)
         add_driver(vd, vlog_param(target, i), where);

      return;
   }

   vlog_node_t decl = NULL;
   int64_t low, high;
   if (driven_bits(vd, target, &decl, &low, &high) == PREFIX_UNKNOWN)
      return;
   else if (hset_contains(vd->reported, decl))
      return;
   else if (strchr(istr(vlog_ident(decl)), '#') != NULL)
      return;    // Static variable declared in a block or subroutine

   const int head = (intptr_t)hash_get(vd->map, decl);
   if (head > 0) {
      const driver_t *last = AREF(vd->drivers, head - 1);
      if (last->process == vd->process && last->low <= low
          && last->high >= high)
         return;    // Already checked
   }

   const driver_t new = {
      .where   = where,
      .process = vd->process,
      .kind    = vd->kind,
      .next    = head,
      .low     = low,
      .high    = high,
   };

   check_driver(vd, decl, &new);

   APUSH(vd->drivers, new);
   hash_put(vd->map, decl, (void *)(intptr_t)vd->drivers.count);
}

static void find_drivers_cb(vlog_node_t v, void *context)
{
   vlog_drivers_t *vd = context;

   switch (vlog_kind(v)) {
   case V_BASSIGN:
   case V_NBASSIGN:
   case V_OP_ASSIGN:
   case V_PREFIX:
   case V_POSTFIX:
      add_driver(vd, vlog_target(v), v);
      break;
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (!vlog_has_ref(v) || vlog_has_value(v))
         break;
      else {
         vlog_node_t decl = vlog_ref(v);
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (vlog_subkind(vlog_port(decl, i)) != V_PORT_INPUT)
               add_driver(vd, vlog_param(v, i), v);
         }

         // Include the variables written by the subroutine
         if (vd->subrs == NULL)
            vd->subrs = hset_new(16);

         if (!hset_contains(vd->subrs, decl)) {
            hset_insert(vd->subrs, decl);
            vlog_visit(decl, find_drivers_cb, vd);
         }
      }
      break;
   default:
      break;
   }
}

vlog_drivers_t *vlog_drivers_new(mir_context_t *mc, jit_t *j)
{
   vlog_drivers_t *vd = xcalloc(sizeof(vlog_drivers_t));
   vd->map      = hash_new(64);
   vd->reported = hset_new(4);
   vd->mir      = mc;
   vd->jit      = j;

   return vd;
}

void vlog_drivers_free(vlog_drivers_t *vd)
{
   ACLEAR(vd->drivers);
   hash_free(vd->map);
   hset_free(vd->reported);
   free(vd);
}

void vlog_drivers_add(vlog_drivers_t *vd, vlog_node_t body)
{
   // Check the statements in a module or generate block

   const int nstmts = vlog_stmts(body);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(body, i);
      vd->process = s;

      switch (vlog_kind(s)) {
      case V_INITIAL:
      case V_FINAL:
         vd->kind = DRIVER_ONCE;
         break;
      case V_ALWAYS:
         switch (vlog_subkind(s)) {
         case V_ALWAYS_COMB:  vd->kind = DRIVER_COMB; break;
         case V_ALWAYS_LATCH: vd->kind = DRIVER_LATCH; break;
         case V_ALWAYS_FF:    vd->kind = DRIVER_FF; break;
         default:             vd->kind = DRIVER_ALWAYS; break;
         }
         break;
      case V_ASSIGN:
         vd->kind = DRIVER_ASSIGN;
         add_driver(vd, vlog_target(s), s);
         continue;
      default:
         continue;
      }

      vlog_visit(s, find_drivers_cb, vd);

      if (vd->subrs != NULL) {
         hset_free(vd->subrs);
         vd->subrs = NULL;
      }
   }
}

void vlog_drivers_remove(vlog_drivers_t *vd, vlog_node_t body)
{
   // Forget the variables in a generate block as each iteration of a loop
   // has its own copy

   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) == V_VAR_DECL)
         hash_delete(vd->map, d);
   }
}

void vlog_drivers_add_port(vlog_drivers_t *vd, vlog_node_t map)
{
   // Check a variable connected to an output port

   assert(vlog_kind(map) == V_PORT_MAP);

   vd->kind    = DRIVER_PORT;
   vd->process = map;

   add_driver(vd, vlog_value(map), map);
}
