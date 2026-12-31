//
//  Copyright (C) 2023-2024 Nick Gasson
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
#include "hash.h"
#include "ident.h"
#include "mask.h"
#include "option.h"
#include "phase.h"
#include "psl/psl-fsm.h"
#include "psl/psl-node.h"
#include "psl/psl-phase.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>

#define CANNOT_HANDLE(p) do {                                   \
      fatal_at(psl_loc(p), "cannot handle PSL kind %s in %s",   \
               psl_kind_str(psl_kind(p)),  __FUNCTION__);       \
   } while (0)

static fsm_state_t *build_node(psl_fsm_t *fsm, fsm_state_t *state,
                               psl_node_t p);
static fsm_state_t *build_sequence(psl_fsm_t *fsm, fsm_state_t *state,
                                   psl_node_t p);
static void psl_simplify(psl_fsm_t *fsm, fsm_state_t *first);

static fsm_state_t *add_state(psl_fsm_t *fsm, psl_node_t where)
{
   fsm_state_t *s = pool_calloc(fsm->pool, sizeof(fsm_state_t));
   s->id    = fsm->next_id++;
   s->where = where;

   *(fsm->tail) = s;
   fsm->tail = &(s->next);

   return s;
}

static bool same_guard(psl_guard_t g1, psl_guard_t g2)
{
   if (g1 == g2)
      return true;

   const guard_kind_t g1_kind = psl_guard_kind(g1);
   const guard_kind_t g2_kind = psl_guard_kind(g2);

   if (g1_kind != g2_kind)
      return false;
   else if (g1_kind != GUARD_BINOP)
      return false;

   const guard_binop_t *bop1 = psl_guard_binop(g1);
   const guard_binop_t *bop2 = psl_guard_binop(g2);

   if (bop1->kind != bop2->kind)
      return false;

   return same_guard(bop1->left, bop2->left)
      && same_guard(bop1->right, bop2->right);
}

static void add_edge(psl_fsm_t *fsm, fsm_state_t *from, fsm_state_t *to,
                     edge_kind_t kind, psl_guard_t guard)
{
   fsm_edge_t **p = &(from->edges);
   for (; *p; p = &((*p)->next)) {
      if ((*p)->kind != kind || (*p)->dest != to)
         continue;
      else if (same_guard((*p)->guard, guard))
         return;   // Duplicate edge
   }

   fsm_edge_t *e = pool_malloc(fsm->pool, sizeof(fsm_edge_t));
   e->next  = *p;
   e->kind  = kind;
   e->dest  = to;
   e->guard = guard;

   *p = e;
}

static int64_t get_number(tree_t t)
{
   int64_t result = 0;
   if (!folded_int(t, &result))
      error_at(tree_loc(t), "static value of PSL Number is not known");
   else if (result < 0)
      warn_at(tree_loc(t), "PSL Number %"PRIi64" is negative", result);

   return result;
}

static void get_range(psl_node_t range, int64_t *lo, int64_t *hi)
{
   *lo = get_number(psl_tree(psl_left(range)));
   *hi = get_number(psl_tree(psl_right(range)));

   if (*lo > *hi)
      fatal_at(psl_loc(range), "left bound of PSL range (%"PRIi64") must be "
               "lower than right bound (%"PRIi64")", *lo, *hi);
}

static psl_guard_t make_binop_guard(psl_fsm_t *fsm, binop_kind_t kind,
                                    psl_guard_t left, psl_guard_t right)
{
   if (left == NULL)
      return right;
   else if (right == NULL || left == right)
      return left;

   guard_binop_t *bop = pool_malloc(fsm->pool, sizeof(guard_binop_t));
   bop->kind = kind;
   bop->left = left;
   bop->right = right;

   return tag_pointer(bop, GUARD_BINOP);
}

static inline psl_guard_t or_guard(psl_fsm_t *fsm, psl_guard_t left,
                                   psl_guard_t right)
{
   return make_binop_guard(fsm, BINOP_OR, left, right);
}

static inline psl_guard_t and_guard(psl_fsm_t *fsm, psl_guard_t left,
                                    psl_guard_t right)
{
   return make_binop_guard(fsm, BINOP_AND, left, right);
}

static psl_guard_t not_guard(psl_fsm_t *fsm, psl_guard_t g)
{
   switch (psl_guard_kind(g)) {
   case GUARD_EXPR:
      {
         psl_node_t p = psl_guard_expr(g);
         return tag_pointer(p, p == NULL ? GUARD_FALSE : GUARD_NOT);
      }
   case GUARD_NOT:
      return psl_guard_expr(g);
   case GUARD_BINOP:
      {
         const guard_binop_t *bop = psl_guard_binop(g);
         const binop_kind_t kind =
            bop->kind == BINOP_AND ? BINOP_OR : BINOP_AND;
         return make_binop_guard(fsm, kind, not_guard(fsm, bop->left),
                                 not_guard(fsm, bop->right));
      }
   default:
      should_not_reach_here();
   }
}

static psl_guard_t build_else_guard(psl_fsm_t *fsm, fsm_state_t *state)
{
   psl_guard_t g = NULL;

   for (fsm_edge_t *e = state->edges; e; e = e->next)
      g = and_guard(fsm, g, not_guard(fsm, e->guard));

   return g;
}

static void connect_abort(psl_fsm_t *fsm, fsm_state_t *from, fsm_state_t *to,
                          psl_node_t guard, bit_mask_t *visited)
{
   if (from->edges == NULL)
      return;   // Final state
   else if (mask_test_and_set(visited, from->id))
      return;   // Cycle

   for (fsm_edge_t *e = from->edges; e; e = e->next)
      connect_abort(fsm, e->dest, to, guard, visited);

   add_edge(fsm, from, to, EDGE_EPSILON, guard);
}

static void connect_default(psl_fsm_t *fsm, fsm_state_t *from, fsm_state_t *to,
                            bit_mask_t *visited)
{
   if (mask_test_and_set(visited, from->id))
      return;   // Cycle

   bool have_def = false;
   for (fsm_edge_t *e = from->edges; e; e = e->next) {
      connect_default(fsm, e->dest, to, visited);
      have_def |= e->guard == NULL;
   }

   if (!have_def)
      add_edge(fsm, from, to, EDGE_NEXT, build_else_guard(fsm, from));
}

static fsm_state_t *intersect_fsm(psl_fsm_t *fsm, fsm_state_t *initial,
                                  fsm_state_t *l_initial, fsm_state_t *l_final,
                                  fsm_state_t *r_initial, fsm_state_t *r_final)
{
   // See chapter 3.5 of "Martin, J.C. (2003) Introduction to languages
   // and the theory of computation" for basic idea.

   ihash_t *map = ihash_new((fsm->next_id - initial->id) * 2);

   // Remove all epsilon transitions before continuing
   l_final->accept = true;
   r_final->accept = true;
   psl_simplify(fsm, l_initial);

   fsm_state_t *final = add_state(fsm, l_final->where);

   typedef struct {
      fsm_state_t *left;
      fsm_state_t *right;
      fsm_state_t *into;
   } work_item_t;

   SCOPED_A(work_item_t) worklist = AINIT;

   const work_item_t seed = { l_initial, r_initial, initial };
   APUSH(worklist, seed);

   while (worklist.count > 0) {
      const work_item_t wi = APOP(worklist);

      for (fsm_edge_t *e1 = wi.left->edges; e1; e1 = e1->next) {
         for (fsm_edge_t *e2 = wi.right->edges; e2; e2 = e2->next) {
            fsm_state_t *dest;
            if (e1->dest == e2->dest)
               dest = e1->dest;
            else {
               const uint64_t key = (uint64_t)e1->dest->id << 32 | e2->dest->id;

               if ((dest = ihash_get(map, key)) == NULL) {
                  dest = add_state(fsm, wi.left->where);
                  DEBUG_ONLY(dest->mergekey = key);
                  ihash_put(map, key, dest);

                  const work_item_t new = { e1->dest, e2->dest, dest };
                  APUSH(worklist, new);
               }
            }

            assert(e1->kind == e2->kind);

            psl_guard_t guard = and_guard(fsm, e1->guard, e2->guard);
            add_edge(fsm, wi.into, dest, e1->kind, guard);
         }
      }

      if (wi.left->accept && wi.right->accept) {
         psl_guard_t guard = and_guard(fsm, wi.left->guard, wi.right->guard);
         add_edge(fsm, wi.into, final, EDGE_EPSILON, guard);
      }
   }

   ihash_free(map);
   return final;
}

static fsm_state_t *build_logical(psl_fsm_t *fsm, fsm_state_t *state,
                                  psl_node_t p)
{
   psl_node_t lhs = psl_operand(p, 0);
   psl_node_t rhs = psl_operand(p, 1);

   switch (psl_subkind(p)) {
   case PSL_LOGIC_IFF:
      {
         // Only legal with Boolean HDL expression
         fsm_state_t *left = add_state(fsm, p);
         fsm_state_t *right = add_state(fsm, p);
         fsm_state_t *accept = add_state(fsm, p);
         add_edge(fsm, state, left, EDGE_EPSILON, lhs);
         add_edge(fsm, state, right, EDGE_EPSILON, rhs);
         add_edge(fsm, left, accept, EDGE_EPSILON, rhs);
         add_edge(fsm, right, accept, EDGE_EPSILON, lhs);

         psl_guard_t def = build_else_guard(fsm, state);
         add_edge(fsm, state, accept, EDGE_EPSILON, def);

         return accept;
      }

   case PSL_LOGIC_IF:
      {
         fsm_state_t *left = add_state(fsm, p);
         fsm_state_t *right = build_node(fsm, left, rhs);
         add_edge(fsm, state, left, EDGE_EPSILON, lhs);

         psl_guard_t def = build_else_guard(fsm, state);
         add_edge(fsm, state, right, EDGE_EPSILON, def);

         return right;
      }

   case PSL_LOGIC_OR:
      {
         fsm_state_t *accept = add_state(fsm, p), *final;

         // At least one operand must be Boolean
         if (psl_kind(lhs) == P_HDL_EXPR) {
            add_edge(fsm, state, accept, EDGE_EPSILON, lhs);
            final = build_node(fsm, state, rhs);
         }
         else {
            add_edge(fsm, state, accept, EDGE_EPSILON, rhs);
            final = build_node(fsm, state, lhs);
         }

         add_edge(fsm, final, accept, EDGE_EPSILON, NULL);
         return accept;
      }

   case PSL_LOGIC_AND:
      {
         // Prefer to test a Boolean operand first
         if (psl_kind(rhs) == P_HDL_EXPR) {
            psl_node_t tmp = lhs;
            lhs = rhs;
            rhs = tmp;
         }

         if (psl_kind(lhs) == P_HDL_EXPR) {
            fsm_state_t *right = add_state(fsm, p);
            add_edge(fsm, state, right, EDGE_EPSILON, lhs);
            return build_node(fsm, right, rhs);
         }

         fsm_state_t *accept = add_state(fsm, p);

         for (int i = 0; i < 2; i++) {
            fsm_state_t *fork = add_state(fsm, p);
            add_edge(fsm, state, fork, EDGE_FORK, NULL);

            fsm_state_t *final = build_node(fsm, fork, i == 0 ? lhs : rhs);
            add_edge(fsm, final, accept, EDGE_EPSILON, NULL);
         }

         return accept;
      }

   default:
      CANNOT_HANDLE(p);
   }
}

static fsm_state_t *build_until(psl_fsm_t *fsm, fsm_state_t *state,
                                psl_node_t p)
{
   psl_node_t lhs = psl_operand(p, 0);
   psl_node_t rhs = psl_operand(p, 1);

   fsm_state_t *wait = add_state(fsm, p);
   wait->strong = !!(psl_flags(p) & PSL_F_STRONG);
   add_edge(fsm, state, wait, EDGE_EPSILON, NULL);

   fsm_state_t *accept = add_state(fsm, p);

   // The accept condition of a state is tested before its other edges
   if (psl_flags(p) & PSL_F_INCLUSIVE) {
      fsm_state_t *test = add_state(fsm, p);
      add_edge(fsm, wait, test, EDGE_EPSILON, lhs);
      add_edge(fsm, test, accept, EDGE_EPSILON, rhs);
      add_edge(fsm, test, wait, EDGE_NEXT, NULL);
   }
   else {
      add_edge(fsm, wait, accept, EDGE_EPSILON, rhs);
      add_edge(fsm, wait, wait, EDGE_NEXT, lhs);
   }

   return accept;
}

static fsm_state_t *build_abort(psl_fsm_t *fsm, fsm_state_t *state,
                                psl_node_t p)
{
   psl_node_t lhs = psl_operand(p, 0);
   psl_node_t rhs = psl_operand(p, 1);

   fsm_state_t *final = build_node(fsm, state, lhs);

   fsm_state_t *sink = add_state(fsm, p);
   sink->accept = true;

   LOCAL_BIT_MASK visited;
   mask_init(&visited, fsm->next_id);

   connect_abort(fsm, state, sink, rhs, &visited);

   return final;
}

static void get_repeat_bounds(psl_node_t p, int *low, int *high, bool *infinite,
                              bool *noncon, bool *goto_rep)
{
   psl_repeat_t kind = psl_subkind(p);

   *low = 0;
   *high = 0;
   *noncon = false;
   *goto_rep = false;
   *infinite = false;

   switch (kind) {
   case PSL_PLUS_REPEAT:
      *low = 1;
      *high = INT32_MAX;
      break;

   case PSL_GOTO_REPEAT:
      *goto_rep = true;
      // Fall-through
   case PSL_EQUAL_REPEAT:
      *noncon = true;
      // Fall-through
   case PSL_TIMES_REPEAT:
      if (psl_has_delay(p)) {
         psl_node_t count = psl_delay(p);
         switch (psl_kind(count)) {
         case P_RANGE:
            *low = get_number(psl_tree(psl_left(count)));
            *high = get_number(psl_tree(psl_right(count)));
            break;
         case P_HDL_EXPR:
            *low = *high = get_number(psl_tree(count));
            break;
         default:
            should_not_reach_here();
         }
      }
      else if (kind == PSL_GOTO_REPEAT)
         *low = *high = 1;
      else {
         *low = 0;
         *high = INT32_MAX;
      }
      break;

   default:
      CANNOT_HANDLE(p);
   }

   if (*high == INT32_MAX) {
      *infinite = true;
      *high = MAX(*low, 1);
   }
}

static bool psl_nullable(psl_node_t p)
{
   // Return true if the sequence also matches the empty path

   switch (psl_kind(p)) {
   case P_REPEAT:
      {
         int low, high;
         bool infinite, noncon, goto_rep;
         get_repeat_bounds(p, &low, &high, &infinite, &noncon, &goto_rep);

         return low <= 0 || (!noncon && psl_nullable(psl_value(p)));
      }

   case P_SERE:
      {
         const psl_sere_kind_t kind = psl_subkind(p);
         const int nops = psl_operands(p);

         if (kind == PSL_SERE_FUSION)
            return false;   // The operands overlap for one cycle

         for (int i = 0; i < nops; i++) {
            if (psl_nullable(psl_operand(p, i)) == (kind == PSL_SERE_OR))
               return kind == PSL_SERE_OR;
         }

         return kind != PSL_SERE_OR;
      }

   case P_CLOCKED:
      return psl_nullable(psl_value(p));

   case P_SEQUENCE_INST:
      return psl_nullable(psl_value(psl_ref(p)));

   default:
      return false;
   }
}

static fsm_state_t *build_padded(psl_fsm_t *fsm, fsm_state_t *state,
                                 psl_node_t p, bool before, bool after)
{
   // Any number of cycles, including none, can come before or after

   if (before) {
      fsm_state_t *wait = add_state(fsm, p);
      add_edge(fsm, state, wait, EDGE_EPSILON, NULL);
      add_edge(fsm, wait, wait, EDGE_NEXT, NULL);
      state = wait;
   }

   fsm_state_t *start = add_state(fsm, p);
   add_edge(fsm, state, start, EDGE_EPSILON, NULL);

   fsm_state_t *final = build_sequence(fsm, start, p);

   if (after) {
      fsm_state_t *wait = add_state(fsm, p);
      add_edge(fsm, final, wait, EDGE_NEXT, NULL);
      add_edge(fsm, wait, wait, EDGE_NEXT, NULL);

      if (psl_nullable(p))
         add_edge(fsm, start, wait, EDGE_EPSILON, NULL);

      fsm_state_t *accept = add_state(fsm, p);
      add_edge(fsm, final, accept, EDGE_EPSILON, NULL);
      add_edge(fsm, wait, accept, EDGE_EPSILON, NULL);

      final = accept;
   }

   return final;
}

static fsm_state_t *build_intersect(psl_fsm_t *fsm, fsm_state_t *state,
                                    psl_node_t p, bool l_before, bool l_after,
                                    bool r_after)
{
   assert(psl_operands(p) == 2);

   fsm_state_t *l_initial = add_state(fsm, p);
   fsm_state_t *l_final =
      build_padded(fsm, l_initial, psl_operand(p, 0), l_before, l_after);

   fsm_state_t *r_initial = add_state(fsm, p);
   fsm_state_t *r_final =
      build_padded(fsm, r_initial, psl_operand(p, 1), false, r_after);

   return intersect_fsm(fsm, state, l_initial, l_final, r_initial, r_final);
}

static fsm_state_t *build_sere(psl_fsm_t *fsm, fsm_state_t *state, psl_node_t p)
{
   // The machine for a sequence only accepts matches that are at least
   // one cycle long: the empty path is handled with psl_nullable

   const psl_sere_kind_t kind = psl_subkind(p);
   const int nops = psl_operands(p);

   switch (kind) {
   case PSL_SERE_FUSION:
      {
         for (int i = 0; i < nops; i++) {
            fsm_state_t *new = build_sequence(fsm, state, psl_operand(p, i));
            if (i + 1 < nops) {
               state = add_state(fsm, p);
               add_edge(fsm, new, state, EDGE_EPSILON, NULL);
            }
            else
               state = new;
         }

         return state;
      }

   case PSL_SERE_CONCAT:
      {
         fsm_state_t *final = add_state(fsm, p);

         int last = nops - 1;
         while (last > 0 && psl_nullable(psl_operand(p, last)))
            last--;

         for (int i = 0; i < nops; i++) {
            fsm_state_t *new = build_sequence(fsm, state, psl_operand(p, i));
            if (i >= last)
               add_edge(fsm, new, final, EDGE_EPSILON, NULL);

            if (i + 1 < nops) {
               fsm_state_t *next = add_state(fsm, p);
               add_edge(fsm, new, next, EDGE_NEXT, NULL);
               if (psl_nullable(psl_operand(p, i)))
                  add_edge(fsm, state, next, EDGE_EPSILON, NULL);
               state = next;
            }
         }

         return final;
      }

   case PSL_SERE_OR:
      {
         fsm_state_t *final = add_state(fsm, p);

         for (int i = 0; i < nops; i++) {
            fsm_state_t *start = add_state(fsm, p);
            add_edge(fsm, state, start, EDGE_EPSILON, NULL);

            fsm_state_t *new = build_sequence(fsm, start, psl_operand(p, i));
            add_edge(fsm, new, final, EDGE_EPSILON, NULL);
         }

         return final;
      }

   case PSL_SERE_EQU_AND:
      return build_intersect(fsm, state, p, false, false, false);

   case PSL_SERE_NEQ_AND:
      {
         // Either operand can complete before the other one
         fsm_state_t *final = add_state(fsm, p);

         for (int i = 0; i < 2; i++) {
            fsm_state_t *start = add_state(fsm, p);
            add_edge(fsm, state, start, EDGE_EPSILON, NULL);

            fsm_state_t *new =
               build_intersect(fsm, start, p, false, i == 0, i == 1);
            add_edge(fsm, new, final, EDGE_EPSILON, NULL);
         }

         return final;
      }

   case PSL_SERE_WITHIN:
      // Equivalent to {[*]; left; [*]} && {right}
      return build_intersect(fsm, state, p, true, true, false);

   default:
      CANNOT_HANDLE(p);
   }
}

static fsm_state_t *build_repeat(psl_fsm_t *fsm, fsm_state_t *state,
                                 psl_node_t p)
{
   int low, high;
   bool infinite, noncon, goto_rep;

   get_repeat_bounds(p, &low, &high, &infinite, &noncon, &goto_rep);

   psl_node_t seq = psl_value(p);
   assert(!noncon || psl_kind(seq) == P_HDL_EXPR);

   // Fewer repetitions are enough if the others can match the empty path
   const bool nullable = psl_nullable(seq);

   fsm_state_t *accept = add_state(fsm, p);
   fsm_state_t *initial = state;

   state = add_state(fsm, p);
   add_edge(fsm, initial, state, EDGE_EPSILON, NULL);

   for (int i = 1; i <= high; i++) {
      fsm_state_t *new = build_sequence(fsm, state, seq);

      if (noncon)
         add_edge(fsm, state, state, EDGE_NEXT, not_guard(fsm, seq));

      if (i >= low || nullable)
         add_edge(fsm, new, accept, EDGE_EPSILON, NULL);

      if (i < high) {
         state = add_state(fsm, p);
         add_edge(fsm, new, state, EDGE_NEXT, NULL);
      }
      else if (infinite)
         add_edge(fsm, new, state, EDGE_NEXT, NULL);
   }

   if (noncon && !goto_rep) {
      // Any number of cycles where the operand is false can follow
      fsm_state_t *wait = add_state(fsm, p);
      add_edge(fsm, accept, wait, EDGE_NEXT, NULL);

      if (low <= 0)
         add_edge(fsm, initial, wait, EDGE_EPSILON, NULL);

      fsm_state_t *final = add_state(fsm, p);
      add_edge(fsm, accept, final, EDGE_EPSILON, NULL);
      add_edge(fsm, wait, final, EDGE_EPSILON, not_guard(fsm, seq));
      add_edge(fsm, wait, wait, EDGE_NEXT, not_guard(fsm, seq));

      return final;
   }

   return accept;
}

static fsm_state_t *build_sequence(psl_fsm_t *fsm, fsm_state_t *state,
                                   psl_node_t p)
{
   switch (psl_kind(p)) {
   case P_HDL_EXPR:
      {
         fsm_state_t *new = add_state(fsm, p);
         add_edge(fsm, state, new, EDGE_EPSILON, p);
         return new;
      }
   case P_SERE:
      return build_sere(fsm, state, p);
   case P_REPEAT:
      return build_repeat(fsm, state, p);
   case P_CLOCKED:
      return build_sequence(fsm, state, psl_value(p));
   case P_SEQUENCE_INST:
      return build_sequence(fsm, state, psl_value(psl_ref(p)));
   default:
      CANNOT_HANDLE(p);
   }
}

typedef struct {
   bit_mask_t   mask;
   fsm_state_t *into;
} subset_t;

typedef struct {
   psl_fsm_t             *fsm;
   psl_node_t             where;
   bool                   strong;
   unsigned               nedges;
   A(subset_t)            subsets;
   A(const fsm_edge_t *)  edges;
   A(psl_guard_t)         known;
} determinise_t;

static bool eval_guard(determinise_t *d, psl_guard_t g, bool *result)
{
   // Try to evaluate the guard with the known values of the expressions,
   // otherwise add the first one that is needed as false

   if (g == NULL)
      return (*result = true);

   switch (psl_guard_kind(g)) {
   case GUARD_BINOP:
      {
         const guard_binop_t *bop = psl_guard_binop(g);
         if (!eval_guard(d, bop->left, result))
            return false;
         else if (*result == (bop->kind == BINOP_OR))
            return true;
         else
            return eval_guard(d, bop->right, result);
      }
   case GUARD_EXPR:
   case GUARD_NOT:
      {
         const bool invert = psl_guard_kind(g) == GUARD_NOT;
         psl_guard_t expr = psl_guard_expr(g);

         for (int i = 0; i < d->known.count; i++) {
            if (d->known.items[i] == expr) {
               *result = !invert;
               return true;
            }
            else if (d->known.items[i] == not_guard(d->fsm, expr)) {
               *result = invert;
               return true;
            }
         }

         APUSH(d->known, not_guard(d->fsm, expr));
         return false;
      }
   default:
      should_not_reach_here();
   }
}

static void expand_subset(determinise_t *d, fsm_state_t *into, int nstates)
{
   // Add one edge for each distinct result of the guards

   subset_t next = {};
   mask_init(&next.mask, nstates);

   for (int i = 0; i < d->edges.count; i++) {
      bool taken;
      if (!eval_guard(d, d->edges.items[i]->guard, &taken)) {
         mask_free(&next.mask);

         const int pos = d->known.count - 1;
         expand_subset(d, into, nstates);
         assert(d->known.count == pos + 1);

         d->known.items[pos] = not_guard(d->fsm, d->known.items[pos]);
         expand_subset(d, into, nstates);

         ATRIM(d->known, pos);
         return;
      }
      else if (taken)
         mask_set(&next.mask, d->edges.items[i]->dest->id);
   }

   if (mask_popcount(&next.mask) == 0) {
      mask_free(&next.mask);
      return;
   }

   if (d->nedges++ > 2000)
      fatal_at(psl_loc(d->where), "sorry, this PSL sequence is too complex");

   psl_guard_t guard = NULL;
   for (int i = 0; i < d->known.count; i++)
      guard = and_guard(d->fsm, guard, d->known.items[i]);

   for (int i = 0; i < d->subsets.count; i++) {
      if (mask_eq(&next.mask, &(d->subsets.items[i].mask))) {
         add_edge(d->fsm, into, d->subsets.items[i].into, EDGE_NEXT, guard);
         mask_free(&next.mask);
         return;
      }
   }

   next.into = add_state(d->fsm, d->where);
   next.into->strong = d->strong;
   add_edge(d->fsm, into, next.into, EDGE_NEXT, guard);
   APUSH(d->subsets, next);
}

static fsm_state_t *determinise(psl_fsm_t *fsm, fsm_state_t *initial,
                                fsm_state_t *final, psl_node_t p, bool strong)
{
   // Every active state of a property has to succeed but only one of the
   // possible matches of a sequence has to complete.  Use the subset
   // construction so that a single state is active for each evaluation.

   final->accept = true;
   psl_simplify(fsm, initial);

   const int nstates = fsm->next_id;
   fsm_state_t **states LOCAL = xcalloc_array(nstates, sizeof(fsm_state_t *));
   for (fsm_state_t *it = initial; it; it = it->next)
      states[it->id] = it;

   determinise_t d = { .fsm = fsm, .where = p, .strong = strong };

   fsm_state_t *accept = add_state(fsm, p);

   subset_t first = { .into = add_state(fsm, p) };
   first.into->strong = strong;
   mask_init(&first.mask, nstates);
   mask_set(&first.mask, initial->id);
   APUSH(d.subsets, first);

   for (int i = 0; i < d.subsets.count; i++) {
      fsm_state_t *into = d.subsets.items[i].into;
      bool always = false;

      ATRIM(d.edges, 0);

      size_t bit = -1;
      while (mask_iter(&(d.subsets.items[i].mask), &bit)) {
         if (states[bit]->accept) {
            add_edge(fsm, into, accept, EDGE_EPSILON, states[bit]->guard);
            always |= states[bit]->guard == NULL;
         }

         for (const fsm_edge_t *e = states[bit]->edges; e; e = e->next) {
            assert(e->kind == EDGE_NEXT);
            APUSH(d.edges, e);
         }
      }

      if (!always)
         expand_subset(&d, into, nstates);

      assert(d.known.count == 0);
   }

   initial->accept = false;
   initial->edges = NULL;
   add_edge(fsm, initial, first.into, EDGE_EPSILON, NULL);

   for (int i = 0; i < d.subsets.count; i++)
      mask_free(&(d.subsets.items[i].mask));

   ACLEAR(d.subsets);
   ACLEAR(d.edges);
   ACLEAR(d.known);

   return accept;
}

static fsm_state_t *build_weak_sequence(psl_fsm_t *fsm, fsm_state_t *state,
                                        psl_node_t p)
{
   if (fsm->kind == FSM_COVER || fsm->kind == FSM_NEVER)
      return build_sequence(fsm, state, p);   // Every match is reported
   else if (psl_nullable(p)) {
      fsm_state_t *accept = add_state(fsm, p);
      add_edge(fsm, state, accept, EDGE_EPSILON, NULL);
      return accept;
   }

   fsm_state_t *initial = add_state(fsm, p);
   fsm_state_t *final = build_sequence(fsm, initial, p);
   fsm_state_t *accept = determinise(fsm, initial, final, p, false);

   add_edge(fsm, state, initial, EDGE_EPSILON, NULL);

   return accept;
}

static fsm_state_t *build_next(psl_fsm_t *fsm, fsm_state_t *state, psl_node_t p)
{
   const bool strong = !!(psl_flags(p) & PSL_F_STRONG);

   if (psl_has_delay(p)) {
      const int cycles = get_number(psl_tree(psl_delay(p)));
      for (int i = 0; i < cycles; i++) {
         fsm_state_t *new = add_state(fsm, p);
         new->strong = strong;
         add_edge(fsm, state, new, EDGE_NEXT, NULL);
         state = new;
      }
   }
   else {
      fsm_state_t *new = add_state(fsm, p);
      new->strong = strong;
      add_edge(fsm, state, new, EDGE_NEXT, NULL);
      state = new;
   }

   return build_node(fsm, state, psl_value(p));
}

static fsm_state_t *build_next_a(psl_fsm_t *fsm, fsm_state_t *state, psl_node_t p)
{
   psl_node_t guard = psl_value(p);
   assert(psl_kind(guard) == P_HDL_EXPR);

   bool strong = (psl_flags(p) & PSL_F_STRONG) ? true : false;
   fsm_state_t *curr = state;

   int64_t lo,hi = 0;
   psl_node_t range = psl_delay(p);
   get_range(range, &lo, &hi);

   for (int i = 0; i < hi; i++) {
      fsm_state_t *new = add_state(fsm, p);
      new->strong = strong;
      if (i < lo)
         add_edge(fsm, curr, new, EDGE_NEXT, NULL);
      else
         add_edge(fsm, curr, new, EDGE_NEXT, guard);
      curr = new;
   }

   fsm_state_t *accept = add_state(fsm, p);
   add_edge(fsm, curr, accept, EDGE_EPSILON, guard);

   return accept;
}

static fsm_state_t *build_next_e(psl_fsm_t *fsm, fsm_state_t *state, psl_node_t p)
{
   psl_node_t guard = psl_value(p);
   bool strong = (psl_flags(p) & PSL_F_STRONG) ? true : false;

   fsm_state_t *accept = add_state(fsm, p);
   fsm_state_t *curr = state;

   int64_t lo,hi = 0;
   psl_node_t range = psl_delay(p);
   get_range(range, &lo, &hi);

   for (int i = 0; i <= hi; i++) {
      if (i >= lo)
         add_edge(fsm, curr, accept, EDGE_EPSILON, guard);

      if (i < hi) {
         fsm_state_t *new = add_state(fsm, p);
         new->strong = strong;
         add_edge(fsm, curr, new, EDGE_NEXT, NULL);
         curr = new;
      }
   }

   return accept;
}

static fsm_state_t *build_next_event(psl_fsm_t *fsm, fsm_state_t *state,
                                     psl_node_t p)
{
   if (!psl_has_delay(p) || psl_kind(psl_delay(p)) != P_REPEAT)
      fatal_at(psl_loc(p), "design unit with PSL next_event must be analysed "
               "again with this version");

   psl_node_t repeat = psl_delay(p);
   psl_node_t event = psl_value(repeat);

   int64_t count = 1;
   if (psl_has_delay(repeat)) {
      psl_node_t number = psl_delay(repeat);
      if ((count = get_number(psl_tree(number))) < 1)
         fatal_at(psl_loc(number), "number of next_event operator must be "
                  "positive");
   }

   for (int64_t i = 0; i < count; i++) {
      fsm_state_t *wait = add_state(fsm, p);
      wait->strong = !!(psl_flags(p) & PSL_F_STRONG);
      add_edge(fsm, state, wait, i == 0 ? EDGE_EPSILON : EDGE_NEXT, NULL);

      state = add_state(fsm, p);
      add_edge(fsm, wait, state, EDGE_EPSILON, event);
      add_edge(fsm, wait, wait, EDGE_NEXT, not_guard(fsm, event));
   }

   return build_node(fsm, state, psl_value(p));
}

static fsm_state_t *build_eventually(psl_fsm_t *fsm, fsm_state_t *state,
                                     psl_node_t p)
{
   psl_node_t value = psl_value(p);
   if (psl_nullable(value))
      return build_weak_sequence(fsm, state, value);

   fsm_state_t *wait = add_state(fsm, p);
   add_edge(fsm, wait, wait, EDGE_NEXT, NULL);

   fsm_state_t *start = add_state(fsm, p);
   add_edge(fsm, wait, start, EDGE_EPSILON, NULL);

   fsm_state_t *final = build_sequence(fsm, start, value);
   fsm_state_t *accept = determinise(fsm, wait, final, p, true);

   add_edge(fsm, state, wait, EDGE_EPSILON, NULL);

   return accept;
}

static fsm_state_t *build_before(psl_fsm_t *fsm, fsm_state_t *state,
                                 psl_node_t p)
{
   psl_node_t lhs = psl_operand(p, 0);
   psl_node_t rhs = psl_operand(p, 1);

   fsm_state_t *wait = add_state(fsm, p);
   wait->strong = !!(psl_flags(p) & PSL_F_STRONG);
   add_edge(fsm, state, wait, EDGE_EPSILON, NULL);

   fsm_state_t *accept = add_state(fsm, p);

   // The accept condition of a state is tested before its other edges
   if (psl_flags(p) & PSL_F_INCLUSIVE) {
      add_edge(fsm, wait, accept, EDGE_EPSILON, lhs);
      add_edge(fsm, wait, wait, EDGE_NEXT, not_guard(fsm, rhs));
   }
   else {
      fsm_state_t *test = add_state(fsm, p);
      add_edge(fsm, wait, test, EDGE_EPSILON, not_guard(fsm, rhs));
      add_edge(fsm, test, accept, EDGE_EPSILON, lhs);
      add_edge(fsm, test, wait, EDGE_NEXT, NULL);
   }

   return accept;
}

static fsm_state_t *build_suffix_impl(psl_fsm_t *fsm, fsm_state_t *state,
                                      psl_node_t p)
{
   fsm_state_t *start = add_state(fsm, p);
   add_edge(fsm, state, start, EDGE_EPSILON, NULL);

   fsm_state_t *left = build_sequence(fsm, start, psl_operand(p, 0));
   fsm_state_t *right = add_state(fsm, p);
   fsm_state_t *vacuous = add_state(fsm, p);

   // The left operand may have more than one match so the obligation to
   // check the right operand is separate from the rest of the match
   if (psl_subkind(p) == PSL_SUFFIX_OVERLAP)
      add_edge(fsm, left, right, EDGE_FORK, NULL);
   else
      add_edge(fsm, left, right, EDGE_NEXT, NULL);

   LOCAL_BIT_MASK visited;
   mask_init(&visited, fsm->next_id);
   mask_set(&visited, right->id);

   connect_default(fsm, start, vacuous, &visited);

   fsm_state_t *final = build_node(fsm, right, psl_operand(p, 1));
   add_edge(fsm, vacuous, final, EDGE_EPSILON, NULL);

   return final;
}

static fsm_state_t *build_node(psl_fsm_t *fsm, fsm_state_t *state, psl_node_t p)
{
   switch (psl_kind(p)) {
   case P_NEVER:
      fsm->kind = FSM_NEVER;
      return build_node(fsm, state, psl_value(p));
   case P_ALWAYS:
      fsm->kind = FSM_ALWAYS;
      return build_node(fsm, state, psl_value(p));
   case P_HDL_EXPR:
      return build_sequence(fsm, state, p);
   case P_NEXT:
      return build_next(fsm, state, p);
   case P_NEXT_E:
      return build_next_e(fsm, state, p);
   case P_NEXT_A:
      return build_next_a(fsm, state, p);
   case P_NEXT_EVENT:
      return build_next_event(fsm, state, p);
   case P_SERE:
   case P_REPEAT:
   case P_SEQUENCE_INST:
      return build_weak_sequence(fsm, state, p);
   case P_LOGICAL:
      return build_logical(fsm, state, p);
   case P_UNTIL:
      return build_until(fsm, state, p);
   case P_EVENTUALLY:
      return build_eventually(fsm, state, p);
   case P_ABORT:
      return build_abort(fsm, state, p);
   case P_BEFORE:
      return build_before(fsm, state, p);
   case P_SUFFIX_IMPL:
      return build_suffix_impl(fsm, state, p);
   case P_CLOCKED:
      return build_node(fsm, state, psl_value(p));
   case P_PROPERTY_INST:
      return build_node(fsm, state, psl_value(psl_ref(p)));
   default:
      CANNOT_HANDLE(p);
   }
}

#ifdef DEBUG
static void psl_loops_dfs(psl_fsm_t *fsm, fsm_state_t *state,
                          bit_mask_t *discovered, bit_mask_t *finished)
{
   mask_set(discovered, state->id);

   for (fsm_edge_t *e = state->edges; e; e = e->next) {
      if (e->kind != EDGE_EPSILON || mask_test(finished, e->dest->id))
         continue;
      else if (mask_test(discovered, e->dest->id)) {
         psl_fsm_dump(fsm, "loop");
         fatal_trace("detected loop in PSL state machine %d -> %d",
                     state->id, e->dest->id);
      }
      else
         psl_loops_dfs(fsm, e->dest, discovered, finished);
   }

   mask_clear(discovered, state->id);
   mask_set(finished, state->id);
}

static void psl_detect_loops(psl_fsm_t *fsm)
{
   LOCAL_BIT_MASK discovered, finished;
   mask_init(&discovered, fsm->next_id);
   mask_init(&finished, fsm->next_id);

   for (fsm_state_t *it = fsm->states; it; it = it->next) {
      if (!mask_test(&finished, it->id))
         psl_loops_dfs(fsm, it, &discovered, &finished);
   }

   assert(mask_popcount(&discovered) == 0);
   assert(mask_popcount(&finished) == fsm->next_id);
}
#endif

static void psl_simplify_dfs(psl_fsm_t *fsm, fsm_state_t *state,
                             bit_mask_t *visited)
{
   mask_set(visited, state->id);

   for (fsm_edge_t **p = &(state->edges), *e = *p; e; e = *p) {
      if (e->kind == EDGE_EPSILON) {
         if (!mask_test(visited, e->dest->id))
            psl_simplify_dfs(fsm, e->dest, visited);

         if (e->dest->accept) {
            psl_guard_t guard = and_guard(fsm, e->guard, e->dest->guard);
            if (!state->accept)
               state->guard = guard;
            else if (state->guard == NULL || guard == NULL)
               state->guard = NULL;   // Always accepts
            else
               state->guard = or_guard(fsm, state->guard, guard);
            state->accept = true;
         }

         fsm_edge_t *first = e->dest->edges;
         if (first == NULL)
            *p = e->next;
         else {
            for (fsm_edge_t *e2 = first->next; e2; e2 = e2->next) {
               assert(e2->kind != EDGE_EPSILON);
               psl_guard_t guard = and_guard(fsm, e->guard, e2->guard);
               add_edge(fsm, state, e2->dest, e2->kind, guard);
            }

            assert(first->kind != EDGE_EPSILON);
            e->kind  = first->kind;
            e->dest  = first->dest;
            e->guard = and_guard(fsm, e->guard, first->guard);

            p = &(e->next);
         }
      }
      else
         p = &(e->next);
   }
}

static void psl_simplify(psl_fsm_t *fsm, fsm_state_t *first)
{
   // Only the states added since the first are complete at this point

   LOCAL_BIT_MASK visited;
   mask_init(&visited, fsm->next_id);

   for (fsm_state_t *it = first; it; it = it->next) {
      if (!mask_test(&visited, it->id))
         psl_simplify_dfs(fsm, it, &visited);
   }

   assert(mask_popcount(&visited) == fsm->next_id - first->id);
}

static void psl_prune_dfs(psl_fsm_t *fsm, fsm_state_t *state,
                          bit_mask_t *visited)
{
   if (mask_test_and_set(visited, state->id))
      return;

   state->next = NULL;

   *fsm->tail = state;
   fsm->tail = &(state->next);

   if (state->accept && state->guard == NULL)
      state->edges = NULL;   // Unreachable

   for (fsm_edge_t *e = state->edges; e; e = e->next) {
      assert(e->kind != EDGE_EPSILON);
      psl_prune_dfs(fsm, e->dest, visited);
   }
}

static void psl_prune(psl_fsm_t *fsm)
{
   LOCAL_BIT_MASK visited;
   mask_init(&visited, fsm->next_id);

   fsm_state_t *s0 = fsm->states;
   assert(s0->initial);

   mask_clearall(&visited);
   fsm->next_id = 0;
   fsm->tail    = &(fsm->states);
   fsm->states  = NULL;

   psl_prune_dfs(fsm, s0, &visited);

   for (fsm_state_t *it = fsm->states; it; it = it->next)
      it->id = fsm->next_id++;
}

psl_fsm_t *psl_fsm_new(psl_node_t p, ident_t label)
{
   psl_fsm_t *fsm = xcalloc(sizeof(psl_fsm_t));
   fsm->pool  = pool_new();
   fsm->label = label;
   fsm->tail  = &(fsm->states);
   fsm->src   = p;
   fsm->kind  = psl_kind(p) == P_COVER ? FSM_COVER : FSM_BARE;

   fsm_state_t *initial = add_state(fsm, p), *final = initial;
   initial->initial = true;

   final = build_node(fsm, initial, psl_value(p));
   final->accept = true;

   DEBUG_ONLY(psl_detect_loops(fsm));

   const bool verbose = opt_get_verbose(OPT_PSL_VERBOSE, istr(label));
   if (verbose)
      psl_fsm_dump(fsm, "initial");

   psl_simplify(fsm, fsm->states);
   psl_prune(fsm);

   if (verbose)
      psl_fsm_dump(fsm, "final");

   return fsm;
}

void psl_fsm_free(psl_fsm_t *fsm)
{
   pool_free(fsm->pool);
   free(fsm);
}

bool psl_fsm_repeating(psl_fsm_t *fsm)
{
   return fsm->kind == FSM_COVER || fsm->kind == FSM_ALWAYS
      || fsm->kind == FSM_NEVER;
}

unsigned psl_fsm_matches(psl_fsm_t *fsm)
{
   // Return the number of states that can report a match

   if (fsm->kind != FSM_COVER && fsm->kind != FSM_NEVER)
      return 0;

   unsigned count = 0;
   for (fsm_state_t *it = fsm->states; it; it = it->next) {
      if (it->accept)
         count++;
   }

   return count;
}

guard_kind_t psl_guard_kind(psl_guard_t g)
{
   const unsigned tag = pointer_tag(g);
   switch (tag) {
   case GUARD_EXPR:
   case GUARD_BINOP:
   case GUARD_NOT:
   case GUARD_FALSE:
      return tag;
   default:
      should_not_reach_here();
   }
}

const guard_binop_t *psl_guard_binop(psl_guard_t g)
{
   assert(psl_guard_kind(g) == GUARD_BINOP);
   return untag_pointer(g, guard_binop_t);
}

psl_node_t psl_guard_expr(psl_guard_t g)
{
   switch (pointer_tag(g)) {
   case GUARD_EXPR:
   case GUARD_NOT:
      return untag_pointer(g, struct _psl_node);
   default:
      should_not_reach_here();
   }
}

// LCOV_EXCL_START /////////////////////////////////////////////////////////////

static void psl_dump_guard(psl_guard_t g, text_buf_t *tb, bool nested)
{
   switch (psl_guard_kind(g)) {
   case GUARD_NOT:
      tb_cat(tb, "!");
      // Fall-through
   case GUARD_EXPR:
      {
         psl_node_t p = psl_guard_expr(g);
         assert(psl_kind(p) == P_HDL_EXPR);

         tree_t t = psl_tree(p);

         const bool is_cconv = tree_kind(t) == T_FCALL
            && is_well_known(tree_ident(t)) == W_OP_CCONV;

         vhdl_dump(is_cconv ? tree_param(t, 0) : t, 0);
      }
      break;
   case GUARD_BINOP:
      {
         if (nested) tb_append(tb, '(');

         const guard_binop_t *bop = psl_guard_binop(g);
         psl_dump_guard(bop->left, tb, true);

         switch (bop->kind) {
         case BINOP_AND: tb_cat(tb, " && "); break;
         case BINOP_OR: tb_cat(tb, " || "); break;
         default: should_not_reach_here();
         }

         psl_dump_guard(bop->right, tb, true);

         if (nested) tb_append(tb, ')');
      }
      break;
   case GUARD_FALSE:
      tb_cat(tb, "false");
      break;
   default:
      should_not_reach_here();
   }
}

static void psl_dump_label(FILE *f, psl_guard_t g)
{
   LOCAL_TEXT_BUF tb = tb_new();
   capture_syntax(tb);
   psl_dump_guard(g, tb, false);

   for (const char *p = tb_get(tb); *p; p++) {
      if (*p == '"')
         fputs("\\\"", f);
      else
         fputc(*p, f);
   }

   capture_syntax(NULL);
}

void psl_fsm_dump(psl_fsm_t *fsm, const char *tag)
{
#ifdef HAVE_POPEN
   // The pipe has to be read also when Graphviz is not installed
   char *cmd LOCAL = xasprintf("dot -Tsvg -o %s.%s.svg || cat >/dev/null",
                               istr(fsm->label), tag);
   FILE *f = popen(cmd, "w");
   if (f == NULL)
      fatal_errno("failed to start dot process");

   fprintf(f, "digraph psl {\n");

   for (fsm_state_t *s = fsm->states; s; s = s->next) {
      if (s->accept || s->initial) {
         fprintf(f, "%d [", s->id);

         if (s->accept) fprintf(f, "peripheries=2,");
         if (s->initial) fprintf(f, "style=bold,");

         if (s->guard != NULL) {
            fprintf(f, "label=\"%d: ", s->id);
            psl_dump_label(f, s->guard);
            fputs("\",", f);
         }

         fputs("];\n", f);
      }
#ifdef DEBUG
      else if (s->mergekey != 0)
         fprintf(f, "%d [label=\"%d (%d ∩ %d)\"]", s->id, s->id,
                 (int)(s->mergekey >> 32), (int)s->mergekey);
#endif

      for (fsm_edge_t *e = s->edges; e; e = e->next) {
         fprintf(f, "%d -> %d [", s->id, e->dest->id);
         if (e->guard != NULL) {
            fprintf(f, "label=\"");
            psl_dump_label(f, e->guard);
            fputs("\",", f);
         }
         if (e->kind == EDGE_EPSILON)
            fputs("style=dashed,", f);
         else if (e->kind == EDGE_FORK)
            fputs("style=dotted,", f);
         fprintf(f, "];\n");
      }
   }

   fprintf(f, "}\n");

   if (pclose(f) != 0)
      warnf("dot process failed");

   debugf("wrote PSL state machine graph to %s.%s.svg", istr(fsm->label), tag);
#else
   warnf("PSL state machine graph is not supported on this platform");
#endif
}

// LCOV_EXCL_STOP //////////////////////////////////////////////////////////////
