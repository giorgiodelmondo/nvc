//
//  Copyright (C) 2025-2026  Nick Gasson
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
#include "object.h"
#include "printf.h"
#include "rt/defs.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-symtab.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#define POISON_NODE (vlog_node_t)-1

typedef A(vlog_node_t) node_list_t;
typedef A(vlog_scope_t *) scope_list_t;

typedef struct {
   vlog_node_t node;
   vlog_node_t group;    // Construct which contains the block
} vlog_block_t;

typedef A(vlog_block_t) block_list_t;

typedef struct {
   ident_t     name;
   vlog_node_t node;
   const char *skipped;   // Declaration without a node in the syntax tree
} vlog_symbol_t;

typedef struct {
   const vlog_scope_t *found;      // Scope with the declaration
   vlog_node_t         decl;
   loc_t               loc;
   unsigned            when;
   bool                imported;   // By a wildcard import of this scope
   bool                is_call;
} vlog_use_t;

typedef struct _vlog_symtab {
   vlog_scope_t    *top;
   hash_t          *scopes;
   mem_pool_t      *pool;
   vlog_net_kind_t  implicit;
   ghash_t         *builtins;
   vlog_node_t      ambiguous;
   unsigned         ndisable;
   vlog_symbol_t    member;     // Last member of a class that was found
   vlog_missing_t  *missing;    // Members missing in a generate block
   hash_t          *uses;       // Last use of a name from an outer scope
   unsigned         clock;
   vlog_scope_t    *found;      // Result of the last search
   bool             imported;
} vlog_symtab_t;

typedef struct _vlog_scope {
   vlog_scope_t  *parent;
   vlog_node_t    container;
   ident_t        qualified;  // Name of the container if not from the parents
   size_t         max_symbols;
   size_t         num_symbols;
   vlog_symbol_t *symbols;
   node_list_t    deferred;
   scope_list_t   imports;
   block_list_t   blocks;
   node_list_t    nested;    // Named blocks inside blocks without a name
   block_list_t   labels;    // Names of immediate assertions
   unsigned       opened;    // Value of the clock
   bool           suppress;
} vlog_scope_t;

typedef struct {
   ident_t       name;
   vlog_kind_t   kind;
   vlog_method_t method;
} vlog_builtin_t;

vlog_symtab_t *vlog_symtab_new(void)
{
   vlog_symtab_t *st = xcalloc(sizeof(vlog_symtab_t));
   st->pool     = pool_new();
   st->scopes   = hash_new(16);
   st->uses     = hash_new(64);
   st->implicit = V_NET_NONE;

   return st;
}

void vlog_symtab_free(vlog_symtab_t *st)
{
   assert(st->top == NULL);
   pool_free(st->pool);
   hash_free(st->scopes);
   hash_free(st->uses);
   ghash_free(st->builtins);
   free(st);
}

static vlog_symbol_t *fresh_symbol_for(vlog_symtab_t *st, ident_t name)
{
   vlog_scope_t *s = st->top;
   assert(s != NULL);
   assert(is_power_of_2(s->max_symbols));

   if (unlikely(s->num_symbols + 1 > s->max_symbols / 2)) {
      const int old_max = s->max_symbols;
      s->max_symbols = MAX(s->max_symbols * 2, 8);

      const vlog_symbol_t *old_symbols = s->symbols;
      size_t size = s->max_symbols * sizeof(vlog_symbol_t);
      s->symbols = pool_calloc(st->pool, size);

      for (int i = 0; i < old_max; i++) {
         if (old_symbols[i].name != NULL) {
            int slot = ident_hash(old_symbols[i].name) & (s->max_symbols - 1);
            for (; ; slot = (slot + 1) & (s->max_symbols - 1)) {
               if (s->symbols[slot].name == NULL) {
                  s->symbols[slot] = old_symbols[i];
                  break;
               }
               else
                  assert(s->symbols[slot].name != old_symbols[i].name);
            }
         }
      }
   }

   for (int slot = ident_hash(name) & (s->max_symbols - 1);;
        slot = (slot + 1) & (s->max_symbols - 1)) {
      if (s->symbols[slot].name == name)
         return &(s->symbols[slot]);
      else if (s->symbols[slot].name == NULL) {
         s->symbols[slot].name = name;
         s->num_symbols++;
         return &(s->symbols[slot]);
      }
   }
}

static const vlog_symbol_t *scope_find(const vlog_scope_t *s, ident_t name)
{
   assert(is_power_of_2(s->max_symbols));

   if (s->num_symbols > 0) {
      for (int slot = ident_hash(name) & (s->max_symbols - 1);
           s->symbols[slot].name != NULL;
           slot = (slot + 1) & (s->max_symbols - 1)) {
         if (s->symbols[slot].name == name)
            return &(s->symbols[slot]);
      }
   }

   return NULL;
}

static const vlog_symbol_t *symbol_for(vlog_symtab_t *st, ident_t name)
{
   st->ambiguous = NULL;
   st->imported = false;

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      st->found = s;

      const vlog_symbol_t *sym = scope_find(s, name);
      if (sym != NULL)
         return sym;

      if (s->container != NULL && vlog_kind(s->container) == V_CLASS_DECL) {
         vlog_node_t owner, d = vlog_class_member(s->container, name, &owner);
         if (d != NULL) {
            st->member.name = name;
            st->member.node = d;
            return &(st->member);
         }
      }

      // Names from a wildcard import are only considered when there is no
      // other declaration in the scope, see 1800-2023 section 26.3
      for (int i = 0; i < s->imports.count; i++) {
         const vlog_symbol_t *it = scope_find(s->imports.items[i], name);
         if (sym == NULL)
            sym = it;
         else if (it != NULL && it->node != sym->node)
            st->ambiguous = it->node;
      }

      if (sym != NULL) {
         st->imported = true;
         return sym;
      }
   }

   return NULL;
}

static void record_use(vlog_symtab_t *st, ident_t name, vlog_node_t decl,
                       const loc_t *loc, bool is_call)
{
   // Remember the last use of a name from an outer scope or a wildcard
   // import: it cannot be declared again in the scopes around the use

   if (st->found == st->top && !st->imported)
      return;

   vlog_use_t *u = hash_get(st->uses, name);
   if (u == NULL) {
      u = pool_calloc(st->pool, sizeof(vlog_use_t));
      hash_put(st->uses, name, u);
   }

   u->found    = st->found;
   u->decl     = decl;
   u->loc      = *loc;
   u->when     = ++(st->clock);
   u->imported = st->imported;
   u->is_call  = is_call;
}

void vlog_symtab_used(vlog_symtab_t *st, ident_t name, const loc_t *loc)
{
   const vlog_symbol_t *sym = symbol_for(st, name);
   if (sym != NULL && sym->node != NULL && sym->node != POISON_NODE)
      record_use(st, name, sym->node, loc, false);
}

void vlog_symtab_check_use(vlog_symtab_t *st, ident_t name, const loc_t *loc,
                           bool is_subr, bool whole_scope)
{
   // See 1800-2023 sections 23.9 and 26.3.  The names used before the
   // declaration still have the earlier meaning.  This is only wrong for
   // a name from a wildcard import, for a call, and if the name declared
   // later is visible in the whole scope.

   const vlog_use_t *u = hash_get(st->uses, name);
   if (u == NULL || u->when <= st->top->opened)
      return;
   else if (is_subr && u->is_call)
      return;   // The declaration may follow the call
   else if (!u->imported && (u->found == st->top
                             || (!u->is_call && !whole_scope)))
      return;

   const vlog_scope_t *s = st->top;
   while (s != NULL && s != u->found)
      s = s->parent;

   if (s == NULL || loc_eq(&(u->loc), loc) || st->top->suppress)
      return;

   diag_t *d = rule_diag(loc);
   diag_printf(d, "%pQ is declared after it was used in this scope with "
               "another meaning", name);
   diag_hint(d, &(u->loc), "used here");
   diag_hint(d, vlog_loc(u->decl), "this declaration was used");
   diag_hint(d, loc, "later declaration");
   diag_emit(d);

   hash_delete(st->uses, name);
}

void vlog_symtab_push(vlog_symtab_t *st, vlog_node_t v)
{
   vlog_scope_t *s = pool_calloc(st->pool, sizeof(vlog_scope_t));
   s->parent    = st->top;
   s->container = v;
   s->opened    = ++(st->clock);

   st->top = s;
}

typedef struct {
   vlog_node_t parent;
   ident_t     name;
   vlog_node_t block;
} find_block_t;

static void find_block_cb(vlog_node_t v, void *context)
{
   find_block_t *fb = context;

   switch (vlog_kind(v)) {
   case V_SEQ_BLOCK:
   case V_FORK:
      if (fb->block == NULL && v != fb->parent && vlog_has_ident(v)
          && vlog_ident(v) == fb->name)
         fb->block = v;
      break;
   default:
      break;
   }
}

vlog_node_t vlog_symtab_module(vlog_symtab_t *st)
{
   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container != NULL && vlog_kind(s->container) == V_MODULE)
         return s->container;
   }

   return NULL;
}

bool vlog_symtab_in_outer_scope(vlog_symtab_t *st, vlog_node_t v)
{
   // True if the name is declared around the current scope rather than in
   // it or imported

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      const vlog_symbol_t *sym = scope_find(s, vlog_ident(v));
      if (sym != NULL && sym->node == v)
         return s != st->top;
   }

   return false;
}

static bool inside_module(vlog_symtab_t *st)
{
   return vlog_symtab_module(st) != NULL;
}

static int64_t disable_number(vlog_symtab_t *st)
{
   // The processes of a module may also run the blocks of packages and
   // classes, which must have different numbers

   ident_t unit = NULL;
   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container != NULL)
         unit = object_ident(vlog_to_object(s->container)) ?: unit;
   }

   int64_t number = ++(st->ndisable);
   if (unit != NULL)
      number += (int64_t)(ident_hash(unit) & 0xffff) << 12;
   if (!inside_module(st))
      number |= DISABLE_GLOBAL;

   return number;
}

static bool may_run_twice(vlog_scope_t *s)
{
   // True if several processes can execute a block declared in this scope
   // at the same time

   for (vlog_scope_t *it = s; it != NULL; it = it->parent) {
      if (it->container == NULL)
         continue;

      switch (vlog_kind(it->container)) {
      case V_TASK_DECL:
      case V_FORK:
         return true;
      case V_FUNC_DECL:
         return false;   // Cannot contain timing controls
      default:
         break;
      }
   }

   return false;
}

static bool bind_disable(vlog_symtab_t *st, vlog_scope_t *s, vlog_node_t v)
{
   // Find the block named by a disable statement in this scope.  A block
   // which does not contain the statement is given a number to identify the
   // processes that execute it.

   ident_t name = ident_until(vlog_ident(v), '.');
   ident_t rest = ident_from(vlog_ident(v), '.');

   vlog_node_t block = NULL;
   for (int i = 0; i < s->blocks.count && block == NULL; i++) {
      if (vlog_ident(s->blocks.items[i].node) == name)
         block = s->blocks.items[i].node;
   }

   for (int i = 0; i < s->nested.count && block == NULL; i++) {
      if (vlog_ident(s->nested.items[i]) == name)
         block = s->nested.items[i];
   }

   if (block == NULL && s->container != NULL
       && vlog_kind(s->container) == V_CLASS_DECL) {
      // The body of a method is parsed after the end of the class
      vlog_node_t owner, m = vlog_class_member(s->container, name, &owner);
      if (m != NULL && vlog_kind(m) == V_TASK_DECL)
         block = m;
   }

   const vlog_symbol_t *sym = NULL;
   if (block == NULL && ((sym = scope_find(s, name)) == NULL
                         || sym->node == NULL))
      return false;
   else if (sym != NULL && sym->node == POISON_NODE)
      return true;

   while (rest != NULL) {
      // Blocks inside this one
      find_block_t fb = {
         .parent = block ?: sym->node,
         .name   = ident_until(rest, '.')
      };
      vlog_visit(fb.parent, find_block_cb, &fb);

      if (fb.block == NULL)
         return false;

      block = fb.block;
      name = fb.name;
      rest = ident_from(rest, '.');
   }

   vlog_node_t d = block ?: sym->node;
   switch (vlog_kind(d)) {
   case V_SEQ_BLOCK:
   case V_FORK:
      if (block != NULL) {
         for (vlog_scope_t *it = s; it != NULL; it = it->parent) {
            if (it->container != NULL
                && vlog_kind(it->container) == V_FUNC_DECL)
               return true;   // Cannot wait for a process
         }

         if (vlog_ival(block) == 0)
            vlog_set_ival(block, disable_number(st));

         vlog_set_ival(v, vlog_ival(block));
      }
      else if (may_run_twice(s)) {
         // The statement is inside the block but ends it in all processes
         if (vlog_ival(d) == 0)
            vlog_set_ival(d, disable_number(st));

         vlog_set_ival(v, vlog_ival(d));
      }
      break;
   case V_TASK_DECL:
      {
         for (vlog_scope_t *it = st->top; it != NULL; it = it->parent) {
            if (it->container == d)
               break;
            else if (it->container != NULL
                     && vlog_kind(it->container) == V_FUNC_DECL)
               return true;   // Cannot wait for a process
         }

         if (vlog_ival(d) == 0
             && arena_frozen(object_arena(vlog_to_object(d)))) {
            error_at(vlog_loc(v), "sorry, task %pQ of a package cannot be "
                     "disabled from another design unit", vlog_ident(d));
            return true;
         }

         if (vlog_ival(d) == 0)
            vlog_set_ival(d, disable_number(st));

         vlog_set_ival(v, vlog_ival(d));
      }
      break;
   default:
      {
         diag_t *dd = diag_new(DIAG_ERROR, vlog_loc(v));
         diag_printf(dd, "cannot disable %pQ", name);
         diag_hint(dd, vlog_loc(d), "%pQ declared here", name);
         diag_emit(dd);
      }
      break;
   }

   return true;
}

static bool is_subroutine_or_block(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_FUNC_DECL:
   case V_TASK_DECL:
   case V_SEQ_BLOCK:
   case V_FORK:
   case V_GEN_BLOCK:
   case V_FOR_LOOP:
   case V_FOREACH:
   case V_ARRAY_METHOD:
      return true;
   default:
      return false;
   }
}

static bool is_module_call(const vlog_scope_t *s, vlog_node_t v)
{
   if (s->container == NULL || vlog_kind(s->container) != V_MODULE)
      return false;

   const vlog_kind_t kind = vlog_kind(v);
   return (kind == V_USER_FCALL || kind == V_USER_TCALL) && !vlog_has_value(v);
}

static bool is_module_decl(vlog_node_t container, vlog_node_t v)
{
   if (vlog_kind(container) != V_MODULE)
      return false;

   const int ndecls = vlog_decls(container);
   for (int i = 0; i < ndecls; i++) {
      if (vlog_decl(container, i) == v)
         return true;
   }

   return false;
}

static bool can_declare_later(vlog_symtab_t *st, vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NET_DECL:
   case V_VAR_DECL:
      return true;
   case V_SPECPARAM:
      // Only the order of those in a specify block is free
      return !is_module_decl(st->top->container, v);
   default:
      return false;
   }
}

typedef struct {
   vlog_node_t ref;
   bool        found;
} depends_t;

static void find_ref_cb(vlog_node_t v, void *context)
{
   depends_t *d = context;

   if (v == d->ref)
      d->found = true;
   else if (!d->found && vlog_has_ref(v)) {
      vlog_node_t decl = vlog_ref(v);
      if (vlog_kind(decl) == V_SPECPARAM)
         vlog_visit_only(vlog_value(decl), find_ref_cb, d, V_REF);
   }
}

static bool depends_on_itself(vlog_node_t v, vlog_node_t decl)
{
   // True if the value of a specparam uses the reference to it

   if (vlog_kind(decl) != V_SPECPARAM)
      return false;

   depends_t d = { .ref = v };
   vlog_visit_only(vlog_value(decl), find_ref_cb, &d, V_REF);
   return d.found;
}

static void undeclared_error(vlog_symtab_t *st, vlog_node_t v)
{
   error_at(vlog_loc(v), "no visible declaration for %pQ", vlog_ident(v));
   vlog_symtab_poison(st, vlog_ident(v));
}

static void need_declaration(vlog_symtab_t *st, vlog_node_t v)
{
   // The type of the name must be known here

   if (st == NULL)
      return;

   vlog_node_t ref = v;
   while (vlog_kind(ref) != V_REF) {
      switch (vlog_kind(ref)) {
      case V_BIT_SELECT:
      case V_PART_SELECT:
      case V_MEMBER_REF:
         ref = vlog_value(ref);
         break;
      default:
         return;
      }
   }

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      for (int i = 0; i < s->deferred.count; i++) {
         if (s->deferred.items[i] == ref) {
            for (; i + 1 < s->deferred.count; i++)
               s->deferred.items[i] = s->deferred.items[i + 1];
            ATRIM(s->deferred, s->deferred.count - 1);
            undeclared_error(st, ref);
            return;
         }
      }
   }
}

static void need_declaration_cb(vlog_node_t v, void *ctx)
{
   if (!vlog_has_ref(v))
      need_declaration(ctx, v);
}

void vlog_symtab_initial_value(vlog_symtab_t *st, vlog_node_t value)
{
   // The initial values in a module are evaluated in the order of the
   // declarations

   if (st->top->container == NULL)
      return;

   switch (vlog_kind(st->top->container)) {
   case V_MODULE:
   case V_PROGRAM:
   case V_GEN_BLOCK:
      vlog_visit_only(value, need_declaration_cb, st, V_REF);
      break;
   default:
      break;
   }
}

static bool has_import(const vlog_scope_t *s, ident_t name)
{
   for (int i = 0; i < s->imports.count; i++) {
      if (scope_find(s->imports.items[i], name) != NULL)
         return true;
   }

   return false;
}

void vlog_symtab_resolve(vlog_symtab_t *st)
{
   // Bind names which were used before their declaration

   unsigned wptr = 0;
   for (int i = 0; i < st->top->deferred.count; i++) {
      vlog_node_t v = st->top->deferred.items[i];
      if (vlog_kind(v) == V_DISABLE) {
         if (bind_disable(st, st->top, v))
            continue;
         else if (st->top->container != NULL
                  && !is_subroutine_or_block(st->top->container)) {
            error_at(vlog_loc(v), "no visible label %pQ", vlog_ident(v));
            continue;
         }

         st->top->deferred.items[wptr++] = v;
         continue;
      }

      if (vlog_has_ref(v)) {
         // Found in a package: a subroutine declared in the scope is used
         // instead even if it follows the call, see 1800-2023 section 26.3
         const vlog_symbol_t *sym = scope_find(st->top, vlog_ident(v));
         if (sym != NULL && sym->node != NULL && sym->node != POISON_NODE)
            vlog_set_ref(v, sym->node);
         else if (st->top->container != NULL
                  && vlog_kind(st->top->container) != V_MODULE
                  && !has_import(st->top, vlog_ident(v)))
            st->top->deferred.items[wptr++] = v;
         continue;
      }

      vlog_node_t d = vlog_symtab_query(st, vlog_ident(v));
      if (d != NULL && vlog_kind(v) == V_REF) {
         if (can_declare_later(st, d) && !depends_on_itself(v, d)) {
            diag_t *w = rule_diag(vlog_loc(v));
            diag_printf(w, "%pQ is used before its declaration", vlog_ident(v));
            diag_hint(w, vlog_loc(v), "used here");
            diag_hint(w, vlog_loc(d), "declared here");
            diag_emit(w);
         }
         else {
            error_at(vlog_loc(v), "no visible declaration for %pQ",
                     vlog_ident(v));
            continue;
         }
      }

      if (d != NULL)
         vlog_set_ref(v, d);
      else
         st->top->deferred.items[wptr++] = v;
   }
   ATRIM(st->top->deferred, wptr);

   // Only a subroutine in the compilation unit scope can call another that
   // is declared after it there
   bool defer = false;
   if (st->top->parent != NULL && st->top->container != NULL) {
      const vlog_kind_t kind = vlog_kind(st->top->container);
      defer = st->top->parent->parent != NULL || kind == V_FUNC_DECL
         || kind == V_TASK_DECL || kind == V_CLASS_DECL;
   }
   else if (st->top->parent != NULL)
      defer = true;

   for (int i = 0; i < st->top->deferred.count; i++) {
      vlog_node_t v = st->top->deferred.items[i];
      if (defer)
         APUSH(st->top->parent->deferred, v);
      else if (vlog_kind(v) != V_DISABLE && vlog_has_ref(v))
         continue;
      else if (is_module_call(st->top, v)) {
         // Search upwards for the name in the enclosing instances
         ident_t name = vlog_ident(v);
         warn_at(vlog_loc(v), "no visible declaration for %pQ, it must be "
                 "declared later in this file or in an enclosing instance",
                 name);

         vlog_node_t mr = vlog_new(V_MOD_REF);
         vlog_set_ident(mr, ident_sprintf("%s()", istr(name)));
         vlog_set_loc(mr, vlog_loc(v));

         vlog_node_t href = vlog_new(V_HIER_REF);
         vlog_set_ident(href, name);
         vlog_set_value(href, mr);
         vlog_set_loc(href, vlog_loc(v));

         vlog_set_value(v, href);
         vlog_set_global_flags(href, VLOG_GF_HIER_REF | VLOG_GF_UPWARD_CALL);
      }
      else if (vlog_kind(v) != V_MOD_REF) {
         ident_t name = vlog_ident(v);
         error_at(vlog_loc(v), "no visible declaration for %pQ", name);
         vlog_symtab_poison(st, name);
      }
   }
   ACLEAR(st->top->deferred);
}

void vlog_symtab_pop(vlog_symtab_t *st)
{
   assert(st->top != NULL);

   vlog_symtab_resolve(st);

   vlog_scope_t *s = st->top;
   if (s->parent != NULL && s->container != NULL) {
      bool transparent = false;
      switch (vlog_kind(s->container)) {
      case V_SEQ_BLOCK:
      case V_FORK:
         transparent = !vlog_has_ident(s->container);
         break;
      case V_FOR_LOOP:
      case V_FOREACH:
         transparent = true;
         break;
      default:
         break;
      }

      if (transparent) {
         for (int i = 0; i < s->blocks.count; i++)
            APUSH(s->parent->nested, s->blocks.items[i].node);

         for (int i = 0; i < s->nested.count; i++)
            APUSH(s->parent->nested, s->nested.items[i]);
      }
   }

   ACLEAR(s->imports);
   ACLEAR(s->blocks);
   ACLEAR(s->labels);
   ACLEAR(s->nested);

   st->top = s->parent;
}

vlog_scope_t *vlog_symtab_scope(vlog_symtab_t *st)
{
   return st->top;
}

vlog_scope_t *vlog_symtab_switch(vlog_symtab_t *st, vlog_scope_t *s)
{
   // Continue in another scope, which may be closed, and return the current
   // one.  The scopes are not freed before the symbol table.

   vlog_scope_t *old = st->top;
   st->top = s;
   return old;
}

vlog_scope_t *vlog_symtab_nested(vlog_symtab_t *st, vlog_scope_t *parent)
{
   // Scope where the names in PARENT are visible but the declarations are
   // stored elsewhere, see vlog_symtab_store

   vlog_scope_t *s = pool_calloc(st->pool, sizeof(vlog_scope_t));
   s->parent = parent;
   return s;
}

void vlog_symtab_store(vlog_scope_t *s, vlog_node_t container, ident_t qual)
{
   s->container = container;
   s->qualified = qual;
}

void vlog_symtab_bind(vlog_symtab_t *st, ident_t name, vlog_node_t v)
{
   // Use the name for V in this scope even if V has another name

   fresh_symbol_for(st, name)->node = v;
}

void vlog_symtab_put_global(vlog_symtab_t *st, ident_t name, vlog_node_t v)
{
   vlog_scope_t *save = st->top;
   while (st->top->parent != NULL)
      st->top = st->top->parent;

   fresh_symbol_for(st, name)->node = v;

   st->top = save;
}

void vlog_symtab_leave(vlog_symtab_t *st, vlog_scope_t *s, bool open)
{
   // Names in a scope from vlog_symtab_nested which were not found may still
   // be declared later if the parent is open

   vlog_scope_t *save = st->top;
   st->top = s;

   for (int i = 0; i < s->deferred.count; i++) {
      vlog_node_t v = s->deferred.items[i];
      if (vlog_kind(v) == V_DISABLE)
         error_at(vlog_loc(v), "no visible label %pQ", vlog_ident(v));
      else if (vlog_has_ref(v))
         continue;
      else if (open)
         APUSH(s->parent->deferred, v);
      else {
         vlog_node_t d = vlog_symtab_query(st, vlog_ident(v));
         if (d != NULL)
            vlog_set_ref(v, d);
         else
            undeclared_error(st, v);
      }
   }
   ACLEAR(s->deferred);

   st->top = save;
}

void vlog_symtab_set_implicit(vlog_symtab_t *st, vlog_net_kind_t kind)
{
   st->implicit = kind;
}

static void lookup_member(vlog_symtab_t *st, vlog_node_t v)
{
   vlog_node_t prefix = vlog_value(v), type = vlog_get_type(prefix);
   if (type == NULL)
      need_declaration(st, prefix);

   if (type == NULL && vlog_is_unresolved_name(prefix))
      return;
   else if (type == NULL && vlog_kind(prefix) == V_BIT_SELECT) {
      error_at(vlog_loc(prefix), "selected element is not a struct, union, "
               "or class");
      return;
   }
   else if (type == NULL) {
      if (error_count() == 0)   // Otherwise was earlier error
         error_at(vlog_loc(prefix), "prefix is not a struct, union, or class");
      return;
   }
   else if (is_dependent_type(type))
      return;   // Resolved when the type parameter has a value

   const vlog_kind_t kind = vlog_kind(type);
   if (kind != V_STRUCT_DECL && kind != V_UNION_DECL && kind != V_CLASS_DECL) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(prefix));
      if (vlog_kind(prefix) == V_REF)
         diag_printf(d, "%pQ", vlog_ident(prefix));
      else
         diag_printf(d, "prefix");
      diag_printf(d, " is not a struct, union, or class");
      diag_emit(d);
      return;
   }

   ident_t id = vlog_ident(v);

   const int ndecls = vlog_decls(type);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(type, i);
      if (vlog_ident(d) == id) {
         vlog_set_ref(v, d);
         return;
      }
   }

   if (st != NULL && st->missing != NULL && kind != V_CLASS_DECL) {
      // Only an error if this generate block is elaborated
      if (st->missing->text == NULL) {
         st->missing->loc  = *vlog_loc(v);
         st->missing->text =
            xasprintf("%s has no field named '%s'",
                      kind == V_STRUCT_DECL ? "struct" : "union", istr(id));
      }
      return;
   }

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
   if (kind == V_STRUCT_DECL || kind == V_UNION_DECL)
      diag_printf(d, "%s ", kind == V_STRUCT_DECL ? "struct" : "union");
   else
      diag_printf(d, "class %pQ ", vlog_ident(type));
   diag_printf(d, "has no field named %pQ", id);
   diag_hint(d, vlog_loc(type), "%s declared here",
             kind == V_STRUCT_DECL ? "struct" :
             kind == V_UNION_DECL ? "union" : "class");
   diag_emit(d);
}

static uint32_t hash_builtin_cb(const void *key)
{
   const vlog_builtin_t *b = key;
   return ident_hash(b->name) ^ knuth_hash(b->kind);
}

static bool cmp_builtin_cb(const void *a, const void *b)
{
   const vlog_builtin_t *ba = a, *bb = b;
   return ba->name == bb->name && ba->kind == bb->kind;
}

static vlog_method_t get_builtin_method(vlog_symtab_t *st, vlog_kind_t kind,
                                        ident_t name)
{
   static const struct {
      const char     name[10];
      vlog_kind_t    kind;
      vlog_method_t  method;
   } tab[] = {
      { "first", V_ENUM_DECL, V_METHOD_ENUM_FIRST },
      { "last",  V_ENUM_DECL, V_METHOD_ENUM_LAST },
      { "next",  V_ENUM_DECL, V_METHOD_ENUM_NEXT },
      { "prev",  V_ENUM_DECL, V_METHOD_ENUM_PREV },
      { "num",   V_ENUM_DECL, V_METHOD_ENUM_NUM },
      { "name",  V_ENUM_DECL, V_METHOD_ENUM_NAME },
      { "triggered", V_DATA_TYPE, V_METHOD_EVENT_TRIGGERED },
      { "len", V_DATA_TYPE, V_METHOD_STRING_LEN },
      { "getc", V_DATA_TYPE, V_METHOD_STRING_GETC },
      { "toupper", V_DATA_TYPE, V_METHOD_STRING_TOUPPER },
      { "tolower", V_DATA_TYPE, V_METHOD_STRING_TOLOWER },
      { "compare", V_DATA_TYPE, V_METHOD_STRING_COMPARE },
      { "icompare", V_DATA_TYPE, V_METHOD_STRING_ICOMPARE },
      { "substr", V_DATA_TYPE, V_METHOD_STRING_SUBSTR },
      { "atoi", V_DATA_TYPE, V_METHOD_STRING_ATOI },
      { "atohex", V_DATA_TYPE, V_METHOD_STRING_ATOHEX },
      { "atooct", V_DATA_TYPE, V_METHOD_STRING_ATOOCT },
      { "atobin", V_DATA_TYPE, V_METHOD_STRING_ATOBIN },
      { "atoreal", V_DATA_TYPE, V_METHOD_STRING_ATOREAL },
      { "putc", V_DATA_TYPE, V_METHOD_STRING_PUTC },
      { "itoa", V_DATA_TYPE, V_METHOD_STRING_ITOA },
      { "hextoa", V_DATA_TYPE, V_METHOD_STRING_HEXTOA },
      { "octtoa", V_DATA_TYPE, V_METHOD_STRING_OCTTOA },
      { "bintoa", V_DATA_TYPE, V_METHOD_STRING_BINTOA },
      { "realtoa", V_DATA_TYPE, V_METHOD_STRING_REALTOA },
   };

   if (st->builtins == NULL) {
      st->builtins = ghash_new(ARRAY_LEN(tab) * 2 + 1, hash_builtin_cb,
                               cmp_builtin_cb);

      vlog_builtin_t *bs = pool_malloc_array(st->pool, ARRAY_LEN(tab),
                                             sizeof(vlog_builtin_t));
      for (int i = 0; i < ARRAY_LEN(tab); i++) {
         bs[i].name   = ident_new(tab[i].name);
         bs[i].kind   = tab[i].kind;
         bs[i].method = tab[i].method;

         ghash_put(st->builtins, &bs[i], &bs[i]);
      }
   }

   const vlog_builtin_t query = { name, kind };

   vlog_builtin_t *b = ghash_get(st->builtins, &query);
   if (b == NULL)
      return V_METHOD_USER;

   return b->method;
}

static void lookup_queue_method(vlog_node_t v, data_type_t dt)
{
   // See 1800-2023 sections 15.3 and 15.4

   static const struct {
      const char    *name;
      data_type_t    type;
      vlog_method_t  method;
   } tab[] = {
      { "get",      DT_SEMAPHORE, V_METHOD_KEY_GET },
      { "try_get",  DT_SEMAPHORE, V_METHOD_KEY_TRY_GET },
      { "put",      DT_SEMAPHORE, V_METHOD_KEY_PUT },
      { "get",      DT_MAILBOX, V_METHOD_QUEUE_GET },
      { "peek",     DT_MAILBOX, V_METHOD_QUEUE_PEEK },
      { "put",      DT_MAILBOX, V_METHOD_QUEUE_PUT },
      { "try_get",  DT_MAILBOX, V_METHOD_QUEUE_TRY_GET },
      { "try_peek", DT_MAILBOX, V_METHOD_QUEUE_TRY_PEEK },
      { "try_put",  DT_MAILBOX, V_METHOD_QUEUE_TRY_PUT },
      { "num",      DT_MAILBOX, V_METHOD_QUEUE_NUM },
      { "self",     DT_PROCESS, V_METHOD_PROCESS_SELF },
      { "status",   DT_PROCESS, V_METHOD_PROCESS_STATUS },
      { "kill",     DT_PROCESS, V_METHOD_PROCESS_KILL },
      { "await",    DT_PROCESS, V_METHOD_PROCESS_AWAIT },
   };

   for (int i = 0; i < ARRAY_LEN(tab); i++) {
      if (tab[i].type == dt && icmp(vlog_ident(v), tab[i].name)) {
         vlog_set_subkind(v, tab[i].method);
         return;
      }
   }

   vlog_set_subkind(v, V_METHOD_USER);

   if (dt == DT_PROCESS) {
      static const char *const other[] = {
         "suspend", "resume", "srandom", "get_randstate", "set_randstate"
      };

      for (int i = 0; i < ARRAY_LEN(other); i++) {
         if (icmp(vlog_ident(v), other[i])) {
            error_at(vlog_loc(v), "sorry, method %pQ of a process is not "
                     "supported", vlog_ident(v));
            return;
         }
      }
   }

   error_at(vlog_loc(v), "a %s has no method named %pQ",
            dt == DT_PROCESS ? "process" : dt == DT_MAILBOX ? "mailbox" : "semaphore", vlog_ident(v));
}

static void lookup_method_call(vlog_symtab_t *st, vlog_node_t v)
{
   vlog_node_t prefix = vlog_value(v), type = vlog_get_type(prefix);
   const bool is_string = vlog_is_string(prefix);
   if (type == NULL && !is_string) {
      need_declaration(st, prefix);

      if (error_count() == 0)
         error_at(vlog_loc(v), "method %pQ is called for an expression which "
                  "does not have a value", vlog_ident(v));
      return;
   }

   const vlog_kind_t kind = is_string ? V_DATA_TYPE : vlog_kind(type);
   if (!is_string && vlog_is_queue(prefix)) {
      lookup_queue_method(v, vlog_subkind(type));
      return;
   }
   else if (kind == V_CLASS_DECL) {
      error_at(vlog_loc(v), "sorry, class method calls are not yet supported");
      return;
   }
   else if (!is_string && is_dependent_type(type)) {
      // The type is an enumeration if the method is one of these: this is
      // checked when the module is analysed again with the actual type
      vlog_method_t m = get_builtin_method(st, V_ENUM_DECL, vlog_ident(v));
      if (m != V_METHOD_USER) {
         vlog_set_subkind(v, m);
         return;
      }

      error_at(vlog_loc(v), "sorry, methods of type parameters are not "
               "supported");
      return;
   }

   vlog_method_t m = get_builtin_method(st, kind, vlog_ident(v));
   if (is_string) {
      if (m == V_METHOD_EVENT_TRIGGERED)
         m = V_METHOD_USER;
   }
   else if (kind == V_DATA_TYPE && (vlog_subkind(type) != DT_EVENT
                                    || m != V_METHOD_EVENT_TRIGGERED))
      m = V_METHOD_USER;

   vlog_set_subkind(v, m);

   if (m == V_METHOD_USER) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(prefix));
      if (vlog_kind(prefix) == V_REF)
         diag_printf(d, "%pQ", vlog_ident(prefix));
      else
         diag_printf(d, "prefix");
      diag_printf(d, " has no method named %pQ", vlog_ident(v));
      diag_emit(d);
   }
}

static bool is_wildcard_import(vlog_symtab_t *st, ident_t name)
{
   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (scope_find(s, name) != NULL)
         return false;
      else if (has_import(s, name))
         return true;
   }

   return false;
}

void vlog_symtab_lookup(vlog_symtab_t *st, vlog_node_t v)
{
   if (vlog_kind(v) != V_DISABLE && vlog_has_ref(v))
      return;

   assert(!loc_invalid_p(vlog_loc(v)));

   switch (vlog_kind(v)) {
   case V_MEMBER_REF:
      lookup_member(st, v);
      return;
   case V_METHOD_CALL:
      lookup_method_call(st, v);
      return;
   case V_DISABLE:
      for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
         if (bind_disable(st, s, v))
            return;
      }

      APUSH(st->top->deferred, v);   // The block may follow
      return;
   default:
      break;
   }

   ident_t name = vlog_ident(v);
   const vlog_symbol_t *sym = symbol_for(st, name);

   if (st->ambiguous != NULL) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "%pQ is imported from more than one package", name);
      diag_hint(d, vlog_loc(sym->node), "first declaration of %pQ", name);
      diag_hint(d, vlog_loc(st->ambiguous), "second declaration of %pQ", name);
      diag_emit(d);
   }

   if (sym != NULL && sym->node == NULL) {
      error_at(vlog_loc(v), "sorry, %s %pQ can only be used in a concurrent "
               "assertion", sym->skipped, name);
      vlog_symtab_poison(st, name);
   }
   else if (sym == NULL && vlog_kind(v) == V_REF
            && st->implicit != V_NET_NONE) {
      // See 1800-2017 section 6.10 "Implicit declarations"
      vlog_node_t decl = vlog_new(V_NET_DECL);
      vlog_set_ident(decl, name);
      vlog_set_loc(decl, vlog_loc(v));
      vlog_set_subkind(decl, st->implicit);

      vlog_node_t dt = vlog_new(V_DATA_TYPE);
      vlog_set_subkind(dt, DT_LOGIC);

      vlog_set_type(decl, dt);

      vlog_set_ref(v, decl);

      // The delayed signals of timing checks belong to the module
      vlog_scope_t *top = st->top;
      if (vlog_kind(top->container) == V_SPECIFY)
         st->top = top->parent;

      vlog_add_decl(st->top->container, decl);

      fresh_symbol_for(st, name)->node = decl;

      st->top = top;
   }
   else if (sym == NULL) {
      switch (vlog_kind(v)) {
      case V_USER_FCALL:
      case V_USER_TCALL:
      case V_MOD_REF:
         // May be declared later
         APUSH(st->top->deferred, v);
         break;
      case V_REF:
         // Accepted with a warning like other tools
         if (inside_module(st)) {
            APUSH(st->top->deferred, v);
            break;
         }
         // Fall-through
      default:
         undeclared_error(st, v);
      }
   }
   else if (sym->node != POISON_NODE) {
      vlog_set_ref(v, sym->node);

      if (sym != &(st->member)) {
         const vlog_kind_t kind = vlog_kind(v);
         record_use(st, name, sym->node, vlog_loc(v),
                    kind == V_USER_FCALL || kind == V_USER_TCALL);
      }

      switch (vlog_kind(v)) {
      case V_USER_FCALL:
      case V_USER_TCALL:
         // The scope may declare a subroutine with this name later
         if (inside_module(st) && is_wildcard_import(st, name))
            APUSH(st->top->deferred, v);
         break;
      default:
         break;
      }
   }
}

static bool is_subroutine(vlog_node_t v)
{
   const vlog_kind_t kind = vlog_kind(v);
   return kind == V_FUNC_DECL || kind == V_TASK_DECL;
}

static void report_duplicate(vlog_symtab_t *st, vlog_node_t v,
                             vlog_node_t prev)
{
   ident_t name = vlog_ident(v);

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
   diag_printf(d, "duplicate declaration of %pQ", name);
   diag_hint(d, vlog_loc(prev), "%pQ was previously declared here", name);
   diag_hint(d, vlog_loc(v), "duplicate declaration");
   diag_suppress(d, name == well_known(W_ERROR) || st->top->suppress);
   diag_emit(d);
}

ident_t vlog_symtab_block_name(vlog_symtab_t *st, unsigned nth)
{
   // Name of a generate block without a label: leading zeros are added if
   // it is already used in the scope, see 1800-2023 section 27.6

   vlog_scope_t *s = st->top;
   ident_t name = ident_sprintf("genblk%u", nth);

   for (int zeros = 1;; zeros++) {
      const vlog_symbol_t *sym = scope_find(s, name);
      bool used = sym != NULL && sym->node != NULL;

      for (int i = 0; !used && i < s->blocks.count; i++)
         used = vlog_ident(s->blocks.items[i].node) == name;

      if (!used)
         return name;

      name = ident_sprintf("genblk%0*u", zeros + snprintf(NULL, 0, "%u", nth),
                           nth);
   }
}

void vlog_symtab_put_block(vlog_symtab_t *st, vlog_node_t b, vlog_node_t group)
{
   // The name of a block is in the same name space as the variables and
   // nets of the scope, see 1800-2023 section 3.13

   ident_t name = vlog_ident(b);
   vlog_scope_t *s = st->top;
   const vlog_symbol_t *sym = scope_find(s, name);
   if (sym != NULL && sym->node != NULL && sym->node != POISON_NODE
       && sym->node != s->container && !is_subroutine(sym->node)) {
      report_duplicate(st, b, sym->node);
      return;
   }

   for (int i = 0; i < s->blocks.count; i++) {
      const vlog_block_t *it = &(s->blocks.items[i]);
      if (vlog_ident(it->node) != name)
         continue;
      else if (it->group != group)
         report_duplicate(st, b, it->node);

      return;
   }

   const vlog_block_t new = { .node = b, .group = group };
   APUSH(s->blocks, new);

   if (st->top->container != NULL
       && vlog_kind(st->top->container) == V_FUNC_DECL
       && vlog_ident(st->top->container) == name)
      rule_at(vlog_loc(b), "the block has the same name as function %pQ which "
              "contains it", name);
}

void vlog_symtab_put_label(vlog_symtab_t *st, vlog_node_t b)
{
   // The name of an immediate assertion is that of a block around it, see
   // 1800-2023 section 16.3, but nothing can refer to it

   ident_t name = vlog_ident(b);
   vlog_scope_t *s = st->top;

   for (int i = 0; i < s->labels.count; i++) {
      vlog_node_t prev = s->labels.items[i].node;
      if (vlog_ident(prev) == name) {
         diag_t *d = rule_diag(vlog_loc(b));
         diag_printf(d, "duplicate assertion label %pQ", name);
         diag_hint(d, vlog_loc(prev), "%pQ was previously declared here", name);
         diag_hint(d, vlog_loc(b), "duplicate label");
         diag_emit(d);
         return;
      }
   }

   const vlog_block_t new = { .node = b };
   APUSH(s->labels, new);

   vlog_symtab_check_use(st, name, vlog_loc(b), false, true);
}

void vlog_symtab_put(vlog_symtab_t *st, vlog_node_t v)
{
   ident_t name = vlog_ident(v);
   vlog_symbol_t *sym = fresh_symbol_for(st, name);

   assert(!loc_invalid_p(vlog_loc(v)));

   if (sym->node == POISON_NODE || sym->node == v)
      return;

   if (sym->node != NULL) {
      switch (vlog_kind(sym->node)) {
      case V_VAR_DECL:
      case V_NET_DECL:
      case V_LOCAL_DECL:
         switch (vlog_kind(v)) {
         case V_PORT_DECL:
         case V_TF_PORT_DECL:
            if (!vlog_has_ref(v)) {
               vlog_set_ref(v, sym->node);
               sym->node = v;
               return;
            }
            break;
         default:
            break;
         }
         break;
      case V_PORT_DECL:
      case V_TF_PORT_DECL:
         if (!vlog_has_ref(sym->node)) {
            switch (vlog_kind(v)) {
            case V_VAR_DECL:
            case V_NET_DECL:
            case V_LOCAL_DECL:
               vlog_set_ref(sym->node, v);
               if (vlog_kind(sym->node) == V_TF_PORT_DECL) {
                  // The members of the type may be used in the body
                  vlog_node_t type = vlog_type(sym->node);
                  if (is_implicit_data_type(type) && vlog_ranges(type) == 0
                      && !(vlog_flags(type) & VLOG_F_SIGNED)) {
                     vlog_node_t dt = vlog_type(v);
                     if (vlog_kind(dt) == V_DATA_TYPE && vlog_ranges(dt) > 0
                         && (vlog_subkind(dt) == DT_LOGIC
                             || vlog_subkind(dt) == DT_BIT))
                        rule_at(vlog_loc(v), "the declaration of argument %pQ "
                                "does not have the range which is given here",
                                name);

                     vlog_set_type(sym->node, dt);
                  }
               }
               return;
            default:
               break;
            }
         }
      default:
         break;
      }

      report_duplicate(st, v, sym->node);
   }

   else if (st->top->container != NULL
            && vlog_kind(st->top->container) == V_FUNC_DECL
            && vlog_ident(st->top->container) == name) {
      // Assignments to the name of a function set its result, see
      // 1800-2023 section 13.4.1
      report_duplicate(st, v, st->top->container);
   }
   else
      vlog_symtab_check_use(st, name, vlog_loc(v), is_subroutine(v),
                            is_subroutine(v));

   sym->node = v;

   for (int i = 0; i < st->top->blocks.count; i++) {
      vlog_node_t b = st->top->blocks.items[i].node;
      if (vlog_ident(b) == name && !is_subroutine(v)) {
         report_duplicate(st, v, b);
         break;
      }
   }
}

void vlog_symtab_put_specparam(vlog_symtab_t *st, vlog_node_t v)
{
   // Those of a specify block are also visible in the module, see 1800-2023
   // section 6.20.5, unless it has something else with this name

   vlog_scope_t *top = st->top;
   if (vlog_kind(top->container) == V_SPECIFY
       && scope_find(top->parent, vlog_ident(v)) == NULL)
      st->top = top->parent;

   vlog_symtab_put(st, v);
   st->top = top;
}

void vlog_symtab_poison(vlog_symtab_t *st, ident_t name)
{
   vlog_symbol_t *sym = fresh_symbol_for(st, name);
   sym->node = POISON_NODE;
}

void vlog_symtab_put_skipped(vlog_symtab_t *st, ident_t name, const char *what)
{
   // Remember the name only to report an error where it is used

   vlog_symbol_t *sym = fresh_symbol_for(st, name);
   sym->skipped = what;
}

vlog_node_t vlog_symtab_query(vlog_symtab_t *st, ident_t name)
{
   const vlog_symbol_t *sym = symbol_for(st, name);
   if (sym == NULL || sym->node == POISON_NODE)
      return NULL;

   return sym->node;
}

vlog_node_t vlog_symtab_query_unit(vlog_symtab_t *st, ident_t name)
{
   // Search only in the compilation unit scope

   vlog_scope_t *save = st->top;
   while (st->top->parent != NULL)
      st->top = st->top->parent;

   vlog_node_t v = vlog_symtab_query(st, name);

   st->top = save;
   return v;
}

vlog_node_t vlog_symtab_query_scope(vlog_symtab_t *st, vlog_node_t scope,
                                    ident_t name)
{
   // Meaning of the name in this scope which encloses the current one

   vlog_scope_t *save = st->top;
   while (st->top->parent != NULL && st->top->container != scope)
      st->top = st->top->parent;

   vlog_node_t v = vlog_symtab_query(st, name);

   st->top = save;
   return v;
}

bool vlog_symtab_imported(vlog_symtab_t *st, vlog_node_t pack)
{
   // True if there is a wildcard import of the package

   const vlog_scope_t *ps = hash_get(st->scopes, pack);
   if (ps == NULL)
      return false;

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      for (int i = 0; i < s->imports.count; i++) {
         if (s->imports.items[i] == ps)
            return true;
      }
   }

   return false;
}

vlog_missing_t *vlog_symtab_defer_missing(vlog_symtab_t *st,
                                          vlog_missing_t *m)
{
   // Save the first reference to a member that does not exist in M instead
   // of reporting an error, and return the previous value

   vlog_missing_t *old = st->missing;
   st->missing = m;
   return old;
}

void vlog_symtab_suppress(vlog_symtab_t *st)
{
   st->top->suppress = true;
}

vlog_node_t vlog_symtab_subr(vlog_symtab_t *st)
{
   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container != NULL) {
         switch (vlog_kind(s->container)) {
         case V_FUNC_DECL:
         case V_TASK_DECL:
            return s->container;
         default:
            break;
         }
      }
   }

   return NULL;
}

bool vlog_symtab_inside(vlog_symtab_t *st, vlog_node_t v)
{
   // True if the declaration or statement V is not finished yet

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container == v)
         return true;
   }

   return false;
}

vlog_node_t vlog_symtab_static_scope(vlog_symtab_t *st)
{
   // Innermost module or generate block which stores static variables

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container != NULL) {
         switch (vlog_kind(s->container)) {
         case V_MODULE:
         case V_PROGRAM:
         case V_GEN_BLOCK:
         case V_PACKAGE:
            return s->container;
         default:
            break;
         }
      }
   }

   return NULL;
}

vlog_node_t vlog_symtab_declaring_scope(vlog_symtab_t *st, vlog_node_t v)
{
   // Module or generate block which contains the declaration V

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container == NULL)
         continue;

      switch (vlog_kind(s->container)) {
      case V_MODULE:
      case V_PROGRAM:
      case V_GEN_BLOCK:
         {
            const int ndecls = vlog_decls(s->container);
            for (int i = 0; i < ndecls; i++) {
               if (vlog_decl(s->container, i) == v)
                  return s->container;
            }
         }
         break;
      default:
         break;
      }
   }

   return NULL;
}

ident_t vlog_symtab_qualified(vlog_symtab_t *st)
{
   ident_t qual = NULL;
   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->qualified != NULL)
         return ident_prefix(s->qualified, qual, '.');
      else if (s->container != NULL)
         qual = ident_prefix(vlog_ident(s->container), qual, '.');
   }

   return qual;
}

ident_t vlog_symtab_static_name(vlog_symtab_t *st)
{
   // Qualified name of the scope which stores static variables

   vlog_scope_t *save = st->top;
   vlog_node_t scope = vlog_symtab_static_scope(st);
   if (scope == NULL)
      return NULL;

   while (st->top->container != scope)
      st->top = st->top->parent;

   ident_t qual = vlog_symtab_qualified(st);

   st->top = save;
   return qual;
}

vlog_node_t vlog_symtab_scope_class(vlog_symtab_t *st)
{
   // The class if the current scope is that of its members

   vlog_node_t c = st->top->container;
   return c != NULL && vlog_kind(c) == V_CLASS_DECL ? c : NULL;
}

vlog_node_t vlog_symtab_class(vlog_symtab_t *st, unsigned nth)
{
   // Class which contains the current scope counting from the innermost

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container != NULL && vlog_kind(s->container) == V_CLASS_DECL
          && nth-- == 0)
         return s->container;
   }

   return NULL;
}

bool vlog_symtab_in_package(vlog_symtab_t *st)
{
   // True for declarations in a package or in the compilation unit scope

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container != NULL) {
         switch (vlog_kind(s->container)) {
         case V_MODULE:
         case V_PROGRAM:
         case V_GEN_BLOCK:
            return false;
         default:
            break;
         }
      }
   }

   return true;
}

static void export_symbol(vlog_symtab_t *st, vlog_node_t v)
{
   vlog_symbol_t *sym = fresh_symbol_for(st, vlog_ident(v));
   if (sym->node == NULL)
      sym->node = v;
}

static void export_enum_names(vlog_symtab_t *st, vlog_node_t dt)
{
   // The names of an enumeration belong to the scope which contains the
   // type declaration

   switch (vlog_kind(dt)) {
   case V_ENUM_DECL:
      {
         const int ndecls = vlog_decls(dt);
         for (int i = 0; i < ndecls; i++)
            export_symbol(st, vlog_decl(dt, i));
      }
      break;
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const int ndecls = vlog_decls(dt);
         for (int i = 0; i < ndecls; i++)
            export_enum_names(st, vlog_type(vlog_decl(dt, i)));
      }
      break;
   case V_DATA_TYPE:
      if (vlog_has_type(dt))
         export_enum_names(st, vlog_type(dt));
      break;
   default:
      break;
   }
}

static vlog_scope_t *scope_for_package(vlog_symtab_t *st, vlog_node_t pack);

static void export_imported(vlog_symtab_t *st, vlog_node_t v)
{
   // Export the names from another package

   vlog_scope_t *from = scope_for_package(st, vlog_ref(v));

   if (vlog_has_ident(v)) {
      const vlog_symbol_t *sym = scope_find(from, vlog_ident(v));
      if (sym != NULL)
         export_symbol(st, sym->node);
   }
   else {
      for (int i = 0; i < from->max_symbols; i++) {
         if (from->symbols[i].name != NULL)
            export_symbol(st, from->symbols[i].node);
      }
   }
}

static vlog_scope_t *scope_for_package(vlog_symtab_t *st, vlog_node_t pack)
{
   // Also used for the names in an interface
   assert(vlog_kind(pack) == V_PACKAGE || vlog_kind(pack) == V_NAMESPACE
          || vlog_is_interface(pack));

   vlog_scope_t *s = hash_get(st->scopes, pack);
   if (s != NULL)
      return s;

   s = pool_calloc(st->pool, sizeof(vlog_scope_t));
   hash_put(st->scopes, pack, s);

   vlog_scope_t *saved = st->top;
   st->top = s;

   const int ndecls = vlog_decls(pack);
   for (int i = 0; i < ndecls * 2; i++) {
      // The declarations of the package hide those which are exported
      vlog_node_t d = vlog_decl(pack, i % ndecls);
      if ((vlog_kind(d) == V_EXPORT_DECL) != (i >= ndecls))
         continue;

      switch (vlog_kind(d)) {
      case V_IMPORT_DECL:
         break;   // Not visible unless exported
      case V_EXPORT_DECL:
         if (vlog_has_ref(d))
            export_imported(st, d);
         else {
            // Exports the names from every import
            for (int j = 0; j < ndecls; j++) {
               vlog_node_t dj = vlog_decl(pack, j);
               if (vlog_kind(dj) == V_IMPORT_DECL)
                  export_imported(st, dj);
            }
         }
         break;
      case V_FUNC_DECL:
      case V_TASK_DECL:
      case V_CLASS_DECL:
      case V_INTERFACE_PORT:
      case V_MODPORT:
         export_symbol(st, d);
         break;
      default:
         export_symbol(st, d);
         if (vlog_has_type(d))
            export_enum_names(st, vlog_type(d));
         break;
      }
   }

   st->top = saved;
   return s;
}

vlog_node_t vlog_symtab_query_package(vlog_symtab_t *st, vlog_node_t pack,
                                      ident_t name)
{
   // The package may be the one which is being analysed
   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container == pack && vlog_kind(pack) == V_PACKAGE) {
         const vlog_symbol_t *own = scope_find(s, name);
         return own != NULL && own->node != POISON_NODE ? own->node : NULL;
      }
   }

   const vlog_symbol_t *sym = scope_find(scope_for_package(st, pack), name);
   return sym != NULL ? sym->node : NULL;
}

vlog_node_t vlog_symtab_own_package(vlog_symtab_t *st, ident_t name)
{
   // The package with this name if it contains the current scope, or the
   // package around the current scope if the name is NULL

   for (vlog_scope_t *s = st->top; s != NULL; s = s->parent) {
      if (s->container != NULL && vlog_kind(s->container) == V_PACKAGE
          && (name == NULL || vlog_ident2(s->container) == name))
         return s->container;
   }

   return NULL;
}

vlog_scope_t *vlog_symtab_reopen(vlog_symtab_t *st, vlog_node_t pack)
{
   // Scope with the names which are visible at the end of a package

   vlog_scope_t *save = st->top;
   while (st->top->parent != NULL)
      st->top = st->top->parent;

   vlog_symtab_push(st, pack);

   const vlog_scope_t *from = scope_for_package(st, pack);
   for (int i = 0; i < from->max_symbols; i++) {
      if (from->symbols[i].name != NULL)
         fresh_symbol_for(st, from->symbols[i].name)->node =
            from->symbols[i].node;
   }

   const int ndecls = vlog_decls(pack);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(pack, i);
      if (vlog_kind(d) == V_IMPORT_DECL)
         vlog_symtab_import(st, d);
   }

   vlog_scope_t *s = st->top;
   st->top = save;
   return s;
}

void vlog_symtab_import(vlog_symtab_t *st, vlog_node_t v)
{
   assert(vlog_kind(v) == V_IMPORT_DECL);

   if (!vlog_has_ref(v))
      return;

   vlog_node_t pack = vlog_ref(v);
   if (!vlog_has_ident(v)) {
      // The names of a package can be used in the package without an import
      if (vlog_symtab_own_package(st, vlog_ident2(pack)) == pack)
         return;

      vlog_scope_t *s = scope_for_package(st, pack);
      APUSH(st->top->imports, s);
      return;
   }

   ident_t name = vlog_ident(v);
   vlog_node_t d = vlog_symtab_query_package(st, pack, name);
   if (d == NULL) {
      error_at(vlog_loc(v), "package %pQ does not contain a declaration "
               "of %pQ", vlog_ident2(pack), name);
      vlog_symtab_poison(st, name);
      return;
   }

   vlog_symbol_t *sym = fresh_symbol_for(st, name);
   if (sym->node == NULL)
      sym->node = d;
   else if (sym->node != d && sym->node != POISON_NODE) {
      diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(diag, "imported name %pQ conflicts with an earlier "
                  "declaration", name);
      diag_hint(diag, vlog_loc(sym->node), "%pQ was previously declared here",
                name);
      diag_emit(diag);
   }
}

void vlog_symtab_open(vlog_symtab_t *st, vlog_node_t v)
{
   // Add the names from the contents of a module or compilation unit which
   // was analysed earlier to the current scope

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      switch (vlog_kind(d)) {
      case V_IMPORT_DECL:
         vlog_symtab_import(st, d);
         break;
      case V_EXPORT_DECL:
      case V_BIND:
         break;
      case V_PORT_DECL:
         fresh_symbol_for(st, vlog_ident(d))->node = d;
         break;
      case V_FUNC_DECL:
      case V_TASK_DECL:
      case V_CLASS_DECL:
      case V_INTERFACE_PORT:
      case V_MODPORT:
         export_symbol(st, d);
         break;
      default:
         export_symbol(st, d);
         if (vlog_has_type(d))
            export_enum_names(st, vlog_type(d));
         break;
      }
   }
}
