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
#include "rt/sva.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

// The state of an evaluation attempt is the property which must hold from
// the next tick of the clock.  Each tick replaces a sequence with its
// derivative: the sequences which remain after one tick with the current
// values.  Nodes with the same contents are only stored once so attempts in
// the same state are found by comparing numbers and are kept as one with a
// count.  The number of different states is finite even if a delay or
// repetition does not have an upper bound.

typedef uint32_t node_id_t;

typedef enum {
   // Sequences
   N_NONE,        // No match
   N_EMPTY,       // Match of zero ticks
   N_ANY,         // One tick with any values
   N_BOOL,        // One tick with an expression which is true
   N_CONCAT,      // Second sequence starts one tick after the first ends
   N_FUSE,        // Second sequence starts at the tick the first ends
   N_REPEAT,
   N_SEQ_OR,
   N_SEQ_AND,

   // Properties
   N_FALSE,       // The kinds with VACUOUS after the name are the results
   N_FALSE_VACUOUS,    // of properties where no antecedent matched
   N_TRUE,
   N_TRUE_VACUOUS,
   N_SEQUENCE,
   N_NOT,
   N_AND,
   N_OR,
   N_IMPLY,       // For each match of the first operand
} node_kind_t;

// Nodes with these numbers always exist
#define ID_NONE          0
#define ID_EMPTY         1
#define ID_ANY           2
#define ID_FALSE         3
#define ID_FALSE_VACUOUS 4
#define ID_TRUE          5
#define ID_TRUE_VACUOUS  6
#define N_FIXED          7

#define MAX_NODES (1 << 20)
#define MIN_LIMIT (1 << 12)

typedef struct {
   node_kind_t kind : 8;
   bool        nullable;   // Sequence has an empty match
   node_id_t   left;
   node_id_t   right;
   int32_t     min;        // Number of the expression for N_BOOL
   int32_t     max;
   node_id_t   chain;      // Next in the same hash bucket
   uint32_t    epoch;      // Tick when the next field was calculated
   node_id_t   next;       // State after this tick
   uint32_t    merge;      // One more than the index of the attempt
   uint32_t    merge_epoch;
} node_t;

typedef struct {
   node_id_t state;
   unsigned  count;
   uint64_t  start;
} attempt_t;

struct _sva_prop {
   node_t          *nodes;
   unsigned         n_nodes;
   unsigned         max_nodes;
   unsigned         limit;       // Collect garbage above this number
   node_id_t       *buckets;
   unsigned         n_buckets;   // Always a power of two
   uint32_t         epoch;
   uint64_t        *values;
   unsigned         n_values;
   node_id_t        root;
   A(node_id_t)     stack;
   A(attempt_t)     attempts;
   A(attempt_t)     next;
   A(sva_result_t)  results;
};

static node_id_t derive(sva_prop_t *p, node_id_t id);

static node_t *get_node(sva_prop_t *p, node_id_t id)
{
   assert(id < p->n_nodes);
   return &(p->nodes[id]);
}

static bool is_nullable(sva_prop_t *p, node_id_t id)
{
   return get_node(p, id)->nullable;
}

static unsigned hash_node(const sva_prop_t *p, const node_t *n)
{
   uint64_t h = n->kind;
   h = h * UINT64_C(0x9e3779b97f4a7c15) + n->left;
   h = h * UINT64_C(0x9e3779b97f4a7c15) + n->right;
   h = h * UINT64_C(0x9e3779b97f4a7c15) + (uint32_t)n->min;
   h = h * UINT64_C(0x9e3779b97f4a7c15) + (uint32_t)n->max;
   return (h ^ (h >> 32)) & (p->n_buckets - 1);
}

static void rehash(sva_prop_t *p, unsigned n_buckets)
{
   free(p->buckets);
   p->buckets = xcalloc_array(n_buckets, sizeof(node_id_t));
   p->n_buckets = n_buckets;

   for (node_id_t i = N_FIXED; i < p->n_nodes; i++) {
      const unsigned slot = hash_node(p, &(p->nodes[i]));
      p->nodes[i].chain = p->buckets[slot];
      p->buckets[slot] = i;
   }
}

static node_id_t add_node(sva_prop_t *p, const node_t *n)
{
   if (p->n_nodes == p->max_nodes) {
      p->max_nodes = MAX(32, p->max_nodes * 2);
      p->nodes = xrealloc_array(p->nodes, p->max_nodes, sizeof(node_t));
   }

   p->nodes[p->n_nodes] = *n;
   return p->n_nodes++;
}

static node_id_t intern(sva_prop_t *p, node_kind_t kind, node_id_t left,
                        node_id_t right, int32_t min, int32_t max,
                        bool nullable)
{
   node_t new = {
      .kind     = kind,
      .left     = left,
      .right    = right,
      .min      = min,
      .max      = max,
      .nullable = nullable,
   };

   if (p->n_nodes >= p->n_buckets)
      rehash(p, p->n_buckets * 2);

   const unsigned slot = hash_node(p, &new);
   for (node_id_t it = p->buckets[slot]; it != 0; it = p->nodes[it].chain) {
      const node_t *n = &(p->nodes[it]);
      if (n->kind == kind && n->left == left && n->right == right
          && n->min == min && n->max == max)
         return it;
   }

   new.chain = p->buckets[slot];
   return (p->buckets[slot] = add_node(p, &new));
}

static void add_fixed_nodes(sva_prop_t *p)
{
   static const node_kind_t kinds[N_FIXED] = {
      [ID_NONE]          = N_NONE,
      [ID_EMPTY]         = N_EMPTY,
      [ID_ANY]           = N_ANY,
      [ID_FALSE]         = N_FALSE,
      [ID_FALSE_VACUOUS] = N_FALSE_VACUOUS,
      [ID_TRUE]          = N_TRUE,
      [ID_TRUE_VACUOUS]  = N_TRUE_VACUOUS,
   };

   assert(p->n_nodes == 0);

   for (int i = 0; i < N_FIXED; i++) {
      node_t n = { .kind = kinds[i], .nullable = i == ID_EMPTY };
      add_node(p, &n);
   }
}

////////////////////////////////////////////////////////////////////////////////
// Constructors which put equivalent nodes in the same form

static node_id_t make_concat(sva_prop_t *p, node_id_t left, node_id_t right)
{
   if (left == ID_NONE || right == ID_NONE)
      return ID_NONE;
   else if (left == ID_EMPTY)
      return right;
   else if (right == ID_EMPTY)
      return left;

   const node_t *l = get_node(p, left);
   if (l->kind == N_CONCAT) {
      const node_id_t first = l->left;
      return make_concat(p, first, make_concat(p, l->right, right));
   }

   return intern(p, N_CONCAT, left, right, 0, 0,
                 is_nullable(p, left) && is_nullable(p, right));
}

static node_id_t make_fuse(sva_prop_t *p, node_id_t left, node_id_t right)
{
   // The sequences share one tick so neither match can be empty
   if (left == ID_NONE || right == ID_NONE || left == ID_EMPTY
       || right == ID_EMPTY)
      return ID_NONE;
   else if (left == ID_ANY && !is_nullable(p, right))
      return right;

   return intern(p, N_FUSE, left, right, 0, 0, false);
}

static node_id_t make_repeat(sva_prop_t *p, node_id_t left, int32_t min,
                             int32_t max)
{
   if (max == 0 || left == ID_EMPTY)
      return ID_EMPTY;
   else if (left == ID_NONE)
      return min == 0 ? ID_EMPTY : ID_NONE;
   else if (min == 1 && max == 1)
      return left;

   return intern(p, N_REPEAT, left, 0, min, max,
                 min == 0 || is_nullable(p, left));
}

static node_id_t make_list(sva_prop_t *p, node_kind_t kind, node_id_t left,
                           node_id_t right)
{
   // An operand of an operator where the order does not matter is a list
   // which is sorted by number and has no duplicates

   if (left == right)
      return left;

   node_id_t lhead = left, ltail = 0, rhead = right, rtail = 0;

   const node_t *l = get_node(p, left);
   if (l->kind == kind) {
      lhead = l->left;
      ltail = l->right;
   }

   const node_t *r = get_node(p, right);
   if (r->kind == kind) {
      rhead = r->left;
      rtail = r->right;
   }

   node_id_t head, tail;
   if (lhead == rhead) {
      head = lhead;
      if (ltail == 0)
         tail = rtail;
      else if (rtail == 0)
         tail = ltail;
      else
         tail = make_list(p, kind, ltail, rtail);
   }
   else if (lhead < rhead) {
      head = lhead;
      tail = ltail == 0 ? right : make_list(p, kind, ltail, right);
   }
   else {
      head = rhead;
      tail = rtail == 0 ? left : make_list(p, kind, left, rtail);
   }

   assert(tail != 0);

   bool nullable = false;
   if (kind == N_SEQ_OR)
      nullable = is_nullable(p, head) || is_nullable(p, tail);

   return intern(p, kind, head, tail, 0, 0, nullable);
}

static node_id_t make_seq_or(sva_prop_t *p, node_id_t left, node_id_t right)
{
   if (left == ID_NONE)
      return right;
   else if (right == ID_NONE)
      return left;

   return make_list(p, N_SEQ_OR, left, right);
}

static node_id_t make_seq_and(sva_prop_t *p, node_id_t left, node_id_t right)
{
   if (left == ID_NONE || right == ID_NONE)
      return ID_NONE;
   else if (left == ID_EMPTY)
      return right;
   else if (right == ID_EMPTY)
      return left;

   return intern(p, N_SEQ_AND, MIN(left, right), MAX(left, right), 0, 0,
                 is_nullable(p, left) && is_nullable(p, right));
}

static node_id_t make_not(sva_prop_t *p, node_id_t left)
{
   switch (left) {
   case ID_FALSE:         return ID_TRUE;
   case ID_FALSE_VACUOUS: return ID_TRUE_VACUOUS;
   case ID_TRUE:          return ID_FALSE;
   case ID_TRUE_VACUOUS:  return ID_FALSE_VACUOUS;
   }

   const node_t *l = get_node(p, left);
   if (l->kind == N_NOT)
      return l->left;

   return intern(p, N_NOT, left, 0, 0, 0, false);
}

static bool is_vacuous(sva_prop_t *p, node_id_t id)
{
   // True if the property would be vacuous without another tick, see
   // 1800-2023 section 16.14.8

   const node_t *n = get_node(p, id);
   switch (n->kind) {
   case N_FALSE_VACUOUS:
   case N_TRUE_VACUOUS:
   case N_IMPLY:
      return true;
   case N_NOT:
      return is_vacuous(p, n->left);
   case N_AND:
   case N_OR:
      return is_vacuous(p, n->left) && is_vacuous(p, n->right);
   default:
      return false;
   }
}

static node_id_t make_and(sva_prop_t *p, node_id_t left, node_id_t right)
{
   // The result is not vacuous if this is the case for one operand so
   // the number of the operand which is true is still needed then

   if (left == ID_FALSE || right == ID_FALSE)
      return ID_FALSE;
   else if (left == ID_FALSE_VACUOUS || right == ID_FALSE_VACUOUS)
      return is_vacuous(p, left) && is_vacuous(p, right)
         ? ID_FALSE_VACUOUS : ID_FALSE;
   else if (left == ID_TRUE_VACUOUS)
      return right;
   else if (right == ID_TRUE_VACUOUS)
      return left;

   return make_list(p, N_AND, left, right);
}

static node_id_t make_or(sva_prop_t *p, node_id_t left, node_id_t right)
{
   if (left == ID_TRUE || right == ID_TRUE)
      return ID_TRUE;
   else if (left == ID_TRUE_VACUOUS || right == ID_TRUE_VACUOUS)
      return is_vacuous(p, left) && is_vacuous(p, right)
         ? ID_TRUE_VACUOUS : ID_TRUE;
   else if (left == ID_FALSE_VACUOUS)
      return right;
   else if (right == ID_FALSE_VACUOUS)
      return left;

   return make_list(p, N_OR, left, right);
}

static node_id_t make_sequence(sva_prop_t *p, node_id_t left)
{
   if (is_nullable(p, left))
      return ID_TRUE;
   else if (left == ID_NONE)
      return ID_FALSE;

   return intern(p, N_SEQUENCE, left, 0, 0, 0, false);
}

static node_id_t make_imply(sva_prop_t *p, node_id_t left, node_id_t right)
{
   if (left == ID_NONE || left == ID_EMPTY)
      return ID_TRUE_VACUOUS;   // There are no more matches

   return intern(p, N_IMPLY, left, right, 0, 0, false);
}

////////////////////////////////////////////////////////////////////////////////
// Next state

static bool get_value(const sva_prop_t *p, unsigned nth)
{
   assert(nth / SVA_WORD_BITS < p->n_values);
   return !!(p->values[nth / SVA_WORD_BITS]
             & (UINT64_C(1) << (nth % SVA_WORD_BITS)));
}

static node_id_t derive_node(sva_prop_t *p, const node_t n)
{
   switch (n.kind) {
   case N_NONE:
   case N_EMPTY:
      return ID_NONE;
   case N_ANY:
      return ID_EMPTY;
   case N_BOOL:
      return get_value(p, n.min) ? ID_EMPTY : ID_NONE;
   case N_CONCAT:
      {
         node_id_t next = make_concat(p, derive(p, n.left), n.right);
         if (is_nullable(p, n.left))
            next = make_seq_or(p, next, derive(p, n.right));
         return next;
      }
   case N_FUSE:
      {
         const node_id_t left = derive(p, n.left);
         node_id_t next = make_fuse(p, left, n.right);
         if (is_nullable(p, left))
            next = make_seq_or(p, next, derive(p, n.right));
         return next;
      }
   case N_REPEAT:
      {
         const int32_t min = MAX(n.min - 1, 0);
         const int32_t max = n.max == SVA_UNBOUNDED ? n.max : n.max - 1;
         return make_concat(p, derive(p, n.left),
                            make_repeat(p, n.left, min, max));
      }
   case N_SEQ_OR:
      return make_seq_or(p, derive(p, n.left), derive(p, n.right));
   case N_SEQ_AND:
      {
         const node_id_t left = derive(p, n.left), right = derive(p, n.right);

         // The match ends with the operand that ends last.  An empty
         // sequence here would mean that the other one can continue.
         node_id_t next = ID_NONE;
         if (left != ID_NONE && right != ID_NONE)
            next = make_seq_and(p, left, right);
         if (is_nullable(p, n.left))
            next = make_seq_or(p, next, right);
         if (is_nullable(p, n.right))
            next = make_seq_or(p, next, left);
         return next;
      }
   case N_FALSE:
      return ID_FALSE;
   case N_FALSE_VACUOUS:
      return ID_FALSE_VACUOUS;
   case N_TRUE:
      return ID_TRUE;
   case N_TRUE_VACUOUS:
      return ID_TRUE_VACUOUS;
   case N_SEQUENCE:
      return make_sequence(p, derive(p, n.left));
   case N_NOT:
      return make_not(p, derive(p, n.left));
   case N_AND:
      return make_and(p, derive(p, n.left), derive(p, n.right));
   case N_OR:
      return make_or(p, derive(p, n.left), derive(p, n.right));
   case N_IMPLY:
      {
         const node_id_t left = derive(p, n.left);
         node_id_t next = make_imply(p, left, n.right);
         if (is_nullable(p, left))
            next = make_and(p, next, derive(p, n.right));
         return next;
      }
   }

   should_not_reach_here();
}

static node_id_t derive(sva_prop_t *p, node_id_t id)
{
   if (id < N_FIXED)
      return derive_node(p, p->nodes[id]);

   const node_t *n = get_node(p, id);
   if (n->epoch == p->epoch)
      return n->next;

   const node_id_t next = derive_node(p, *n);

   // The array may have moved
   p->nodes[id].next = next;
   p->nodes[id].epoch = p->epoch;
   return next;
}

////////////////////////////////////////////////////////////////////////////////
// Garbage collection

static node_id_t copy_node(sva_prop_t *to, sva_prop_t *from, node_id_t id)
{
   if (id < N_FIXED)
      return id;

   node_t *old = get_node(from, id);
   if (old->merge != 0)
      return old->merge;

   const node_id_t left = copy_node(to, from, old->left);
   const node_id_t right = copy_node(to, from, old->right);

   node_id_t new;
   switch (old->kind) {
   case N_SEQ_OR:
   case N_AND:
   case N_OR:
      new = make_list(to, old->kind, left, right);   // Sorted by number
      break;
   case N_SEQ_AND:
      new = make_seq_and(to, left, right);
      break;
   default:
      new = intern(to, old->kind, left, right, old->min, old->max,
                   old->nullable);
      break;
   }

   return (old->merge = new);
}

static void collect_nodes(sva_prop_t *p)
{
   sva_prop_t new = { .n_buckets = 64 };
   new.buckets = xcalloc_array(new.n_buckets, sizeof(node_id_t));
   add_fixed_nodes(&new);

   for (unsigned i = 0; i < p->n_nodes; i++)
      p->nodes[i].merge = 0;

   p->root = copy_node(&new, p, p->root);

   for (int i = 0; i < p->attempts.count; i++) {
      attempt_t *a = AREF(p->attempts, i);
      a->state = copy_node(&new, p, a->state);
   }

   free(p->nodes);
   free(p->buckets);

   p->nodes     = new.nodes;
   p->n_nodes   = new.n_nodes;
   p->max_nodes = new.max_nodes;
   p->buckets   = new.buckets;
   p->n_buckets = new.n_buckets;
   p->limit     = MAX(MIN_LIMIT, 4 * new.n_nodes);
   p->epoch     = 0;
}

////////////////////////////////////////////////////////////////////////////////
// Interface

sva_prop_t *sva_new(void)
{
   sva_prop_t *p = xcalloc(sizeof(sva_prop_t));
   p->n_buckets = 16;
   p->buckets   = xcalloc_array(p->n_buckets, sizeof(node_id_t));
   p->limit     = MIN_LIMIT;

   add_fixed_nodes(p);
   return p;
}

void sva_free(sva_prop_t *p)
{
   ACLEAR(p->stack);
   ACLEAR(p->attempts);
   ACLEAR(p->next);
   ACLEAR(p->results);
   free(p->nodes);
   free(p->buckets);
   free(p->values);
   free(p);
}

static node_id_t delay_ticks(sva_prop_t *p, int64_t min, int64_t max)
{
   return make_repeat(p, ID_ANY, min, max);
}

void sva_push(sva_prop_t *p, sva_node_t kind, int64_t min, int64_t max)
{
   node_id_t left = ID_NONE, right = ID_NONE, new = ID_NONE;

   switch (kind) {
   case SVA_DELAY:
   case SVA_SEQ_AND:
   case SVA_SEQ_OR:
   case SVA_AND:
   case SVA_OR:
   case SVA_OVERLAP:
   case SVA_NEXT_TICK:
      right = APOP(p->stack);
      // Fall-through
   case SVA_START_DELAY:
   case SVA_REPEAT:
   case SVA_SEQUENCE:
   case SVA_NOT:
      left = APOP(p->stack);
      break;
   default:
      break;
   }

   switch (kind) {
   case SVA_BOOL:
      {
         const unsigned words = min / SVA_WORD_BITS + 1;
         if (words > p->n_values) {
            p->values = xrealloc_array(p->values, words, sizeof(uint64_t));
            for (unsigned i = p->n_values; i < words; i++)
               p->values[i] = 0;
            p->n_values = words;
         }

         new = intern(p, N_BOOL, 0, 0, min, 0, false);
      }
      break;
   case SVA_START_DELAY:
      // The same as a delay after an expression which is always true
      right = left;
      left = ID_ANY;
      // Fall-through
   case SVA_DELAY:
      if (min == 0) {
         new = make_fuse(p, left, right);
         min = 1;
      }

      if (max == SVA_UNBOUNDED || max >= min) {
         const int64_t limit = max == SVA_UNBOUNDED ? max : max - 1;
         node_id_t delay = delay_ticks(p, min - 1, limit);
         delay = make_concat(p, delay, right);
         new = make_seq_or(p, new, make_concat(p, left, delay));
      }
      break;
   case SVA_REPEAT:
      new = make_repeat(p, left, min, max);
      break;
   case SVA_SEQ_AND:
      new = make_seq_and(p, left, right);
      break;
   case SVA_SEQ_OR:
      new = make_seq_or(p, left, right);
      break;
   case SVA_SEQUENCE:
      new = make_sequence(p, left);
      break;
   case SVA_NOT:
      new = make_not(p, left);
      break;
   case SVA_AND:
      new = make_and(p, left, right);
      break;
   case SVA_OR:
      new = make_or(p, left, right);
      break;
   case SVA_OVERLAP:
      new = make_imply(p, left, right);
      break;
   case SVA_NEXT_TICK:
      new = make_imply(p, make_concat(p, left, ID_ANY), right);
      break;
   }

   APUSH(p->stack, new);
}

static bool has_empty_property(sva_prop_t *p, node_id_t id)
{
   // A sequence which is used as a property must have a match and this
   // cannot be empty, see 1800-2023 section 16.12.22

   const node_t *n = get_node(p, id);
   switch (n->kind) {
   case N_FALSE:
   case N_TRUE:
      return true;
   case N_NOT:
      return has_empty_property(p, n->left);
   case N_AND:
   case N_OR:
      return has_empty_property(p, n->left)
         || has_empty_property(p, n->right);
   case N_IMPLY:
      return has_empty_property(p, n->right);
   default:
      return false;
   }
}

bool sva_finish(sva_prop_t *p)
{
   assert(p->stack.count == 1);
   p->root = APOP(p->stack);

   return p->root >= N_FIXED && !has_empty_property(p, p->root);
}

void sva_set_values(sva_prop_t *p, unsigned word, uint64_t bits)
{
   assert(word < p->n_values);
   p->values[word] = bits;
}

static void add_result(sva_prop_t *p, const attempt_t *a, bool pass)
{
   for (int i = 0; i < p->results.count; i++) {
      sva_result_t *r = AREF(p->results, i);
      if (r->pass == pass) {
         r->count += a->count;
         r->start = MIN(r->start, a->start);
         return;
      }
   }

   sva_result_t new = { .pass = pass, .count = a->count, .start = a->start };
   APUSH(p->results, new);
}

static void step_attempt(sva_prop_t *p, const attempt_t *a)
{
   const node_id_t state = derive(p, a->state);

   switch (state) {
   case ID_FALSE:
   case ID_FALSE_VACUOUS:
      add_result(p, a, false);
      return;
   case ID_TRUE:
      add_result(p, a, true);
      return;
   case ID_TRUE_VACUOUS:
      return;
   }

   node_t *n = get_node(p, state);
   if (n->merge_epoch == p->epoch) {
      // The oldest attempt is first in the list
      AREF(p->next, n->merge)->count += a->count;
      return;
   }

   n->merge_epoch = p->epoch;
   n->merge = p->next.count;

   attempt_t new = { .state = state, .count = a->count, .start = a->start };
   APUSH(p->next, new);
}

bool sva_step(sva_prop_t *p, uint64_t now, bool start)
{
   // Returns false if there are too many different states

   ARESIZE(p->results, 0);

   if (p->attempts.count == 0 && !start)
      return true;
   else if (p->n_nodes > p->limit) {
      collect_nodes(p);
      if (p->n_nodes > MAX_NODES)
         return false;
   }

   if (unlikely(++(p->epoch) == 0)) {
      for (unsigned i = 0; i < p->n_nodes; i++)
         p->nodes[i].epoch = p->nodes[i].merge_epoch = 0;
      p->epoch = 1;
   }

   ARESIZE(p->next, 0);

   for (int i = 0; i < p->attempts.count; i++)
      step_attempt(p, AREF(p->attempts, i));

   if (start) {
      attempt_t new = { .state = p->root, .count = 1, .start = now };
      step_attempt(p, &new);
   }

   ARESIZE(p->attempts, 0);
   for (int i = 0; i < p->next.count; i++)
      APUSH(p->attempts, AGET(p->next, i));

   return true;
}

void sva_kill(sva_prop_t *p)
{
   ARESIZE(p->attempts, 0);
}

unsigned sva_results(sva_prop_t *p, const sva_result_t **list)
{
   *list = p->results.items;
   return p->results.count;
}
