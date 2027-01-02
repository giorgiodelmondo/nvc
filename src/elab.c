//
//  Copyright (C) 2011-2026  Nick Gasson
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
#include "cov/cov-api.h"
#include "diag.h"
#include "eval.h"
#include "hash.h"
#include "lib.h"
#include "lower.h"
#include "mask.h"
#include "object.h"
#include "option.h"
#include "phase.h"
#include "printf.h"
#include "psl/psl-phase.h"
#include "rt/model.h"
#include "rt/structs.h"
#include "sdf/sdf-util.h"
#include "thread.h"
#include "type.h"
#include "vhdl/vhdl-phase.h"
#include "vlog/vlog-defs.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-symtab.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#define MAX_DEPTH 127    // Limited by vcode type indexes
#define MAX_VLOG_DEPTH 500   // Limited by the size of the stack

typedef A(tree_t) tree_list_t;

typedef struct {
   vlog_node_t  body;
   rt_scope_t  *scope;
} elab_href_t;

typedef A(vlog_node_t) node_list_t;

typedef A(elab_href_t) href_list_t;

typedef struct {
   vlog_node_t  node;
   ident_t     *path;
   unsigned     npath;
   unsigned     uses;
} elab_defparam_t;

typedef struct {
   elab_defparam_t *defparam;
   unsigned         depth;
} defparam_entry_t;

typedef A(defparam_entry_t) defparam_list_t;

typedef struct {
   vlog_node_t  node;
   vlog_node_t  unit;      // Library unit which contains the directive
   ident_t      module;    // Name of the target or NULL for an instance
   unsigned     npaths;
   vlog_node_t *paths;     // Names of target instances
   bool        *found;     // Set for each instance that was found
   bool         active;    // The directive is part of the design
   unsigned     uses;
} elab_bind_t;

typedef A(elab_bind_t *) bind_list_t;

typedef struct {
   bind_list_t  list;
   hash_t      *visited;
} elab_binds_t;

typedef struct {
   hset_t      *visited;   // Packages and modules that use these
   hset_t      *names;     // Names of the blocks
   tree_list_t  blocks;    // Blocks for packages with variables
} elab_packages_t;

typedef struct _bound_module bound_module_t;

typedef struct _bound_module {
   bound_module_t *next;
   vlog_node_t     module;   // Copy with the instances or NULL if invalid
   unsigned        count;
   elab_bind_t   **binds;
} bound_module_t;

typedef struct _elab_ctx elab_ctx_t;
typedef struct _generic_list generic_list_t;

typedef struct _elab_ctx {
   const elab_ctx_t *parent;
   tree_t            out;
   object_t        **roots;
   unsigned          nroots;
   tree_t            inst;
   bool              generate;    // Verilog generate block
   bool              nested;      // Verilog module inside another module
   ident_t           dotted;
   ident_t           cloned;
   lib_t             library;
   jit_t            *jit;
   unit_registry_t  *registry;
   mir_context_t    *mir;
   lower_unit_t     *lowered;
   cover_data_t     *cover;
   sdf_file_t       *sdf;
   hash_t           *modcache;
   hash_t           *mracache;
   rt_model_t       *model;
   rt_scope_t       *scope;
   mem_pool_t       *pool;
   cover_obj_t       cscope;
   unsigned          depth;
   unsigned          errors;
   href_list_t      *hrefs;
   const defparam_list_t *defparams;
   vlog_drivers_t   *drivers;
   bool              interfaces;  // Names in interfaces can be resolved early
   elab_binds_t     *binds;
   elab_packages_t  *packages;
   vlog_node_t       module;      // Library unit of a Verilog instance
   hash_t           *blockcache;
   bool              shared;      // Generate blocks can be shared
   hset_t           *names;       // Dotted names of the Verilog scopes
   hset_t           *paths;       // Parts of the hierarchical names
} elab_ctx_t;

typedef struct {
   ident_t     search;
   ident_t     chosen;
   timestamp_t mtime;
} lib_search_params_t;

typedef struct {
   tree_t       comp;
   tree_t      *result;
   vlog_node_t *mod;
   lib_t        lib;
} synth_binding_params_t;

typedef struct {
   ident_t   name;
   object_t *result;
} find_module_params_t;

typedef struct _generic_list {
   generic_list_t *next;
   ident_t         name;
   char           *value;
   bool            pattern;
   bool            soft;
   unsigned        uses;
} generic_list_t;

typedef struct {
   vlog_node_t module;
   vlog_node_t list;
} elab_special_t;

typedef struct {
   object_t *object;
   ghash_t  *instances;
   ghash_t  *specials;
   ghash_t  *types;          // Values with the types from interfaces
   bound_module_t *bound;
   unsigned  count;
   unsigned  unique;
   vlog_node_t static_copy;  // With local variables stored in the module
   unsigned  nstatic;
   bool      visited;        // The names in it were collected
} mod_cache_t;

typedef struct {
   vlog_node_t body;
   tree_t      block;
   tree_t      wrap;
   tree_t      first;
   cover_obj_t cscope;
} elab_instance_t;

typedef struct _elab_block elab_block_t;

// The elaborated form of a generate construct inside a module body which is
// shared by several instances
typedef struct _elab_block {
   elab_block_t *next;
   ident_t       parent;   // Unit which contains the construct
   vlog_node_t   body;
   tree_t        block;
   tree_t        wrap;
   int           taken;    // Branch of an if-generate
   unsigned      ncopies;  // Iterations of a for-generate
   vlog_node_t  *copies;
} elab_block_t;

static void elab_vhdl_block(tree_t t, const elab_ctx_t *ctx);
static void elab_vhdl_processes(tree_t t, const elab_ctx_t *ctx);
static void elab_vhdl_sub_blocks(tree_t t, const elab_ctx_t *ctx);
static void elab_verilog_sub_blocks(vlog_node_t v, const elab_ctx_t *ctx);
static void elab_split_gate_arrays(vlog_node_t body);
static void elab_unit_calls(vlog_node_t body, const elab_ctx_t *ctx);
static void elab_verilog_processes(vlog_node_t v, const elab_ctx_t *ctx);
static void elab_decls(tree_t t, const elab_ctx_t *ctx);
static void elab_push_scope(tree_t t, elab_ctx_t *ctx);
static void elab_pop_scope(elab_ctx_t *ctx);

static generic_list_t *generic_override = NULL;

static lib_t elab_find_lib(ident_t name, const elab_ctx_t *ctx)
{
   ident_t lib_name = ident_until(name, '.');
   if (lib_name == well_known(W_WORK))
      return ctx->library;
   else
      return lib_require(lib_name);
}

static void elab_find_arch_cb(lib_t lib, ident_t name, int kind, void *context)
{
   lib_search_params_t *params = context;

   ident_t prefix = ident_until(name, '-');

   if (kind != T_ARCH || prefix != params->search)
      return;

   const timestamp_t new_mtime = lib_get_mtime(lib, name);

   if (params->chosen == NULL) {
      params->chosen = name;
      params->mtime  = new_mtime;
   }
   else if (new_mtime > params->mtime) {
      params->chosen = name;
      params->mtime  = new_mtime;
   }
   else if (new_mtime == params->mtime) {
      // Use source file line numbers to break the tie
      tree_t old_unit = lib_get(lib, params->chosen);
      tree_t new_unit = lib_get(lib, name);

      if (old_unit == NULL)
         params->chosen = name;
      else if (new_unit != NULL) {
         const loc_t *old_loc = tree_loc(old_unit);
         const loc_t *new_loc = tree_loc(new_unit);

         if (old_loc->file_ref != new_loc->file_ref)
            warnf("cannot determine which of %pI and %pI is most recently "
                  "modified", params->chosen, name);
         else if (new_loc->first_line >= old_loc->first_line)
            params->chosen = name;
      }
   }
}

static tree_t elab_pick_arch(tree_t entity, lib_t lib, const loc_t *loc,
                             const elab_ctx_t *ctx)
{
   // When an explicit architecture name is not given select the most
   // recently analysed architecture of this entity.  The library that
   // holds the entity is passed when it is known: the name alone is
   // ambiguous for a library called WORK that is not the current one

   tree_t cached = hash_get(ctx->mracache, entity);
   if (cached != NULL)
      return cached;

   ident_t name = tree_ident(entity);
   if (lib == NULL)
      lib = elab_find_lib(name, ctx);
   ident_t search_name =
      ident_prefix(lib_name(lib), ident_rfrom(name, '.'), '.');

   lib_search_params_t params = {
      .search = search_name
   };
   lib_walk_index(lib, elab_find_arch_cb, &params);

   if (params.chosen == NULL)
      fatal_at(loc, "no suitable architecture for %pI", search_name);

   tree_t arch = lib_get(lib, params.chosen);
   hash_put(ctx->mracache, entity, arch);
   return arch;
}

static tree_t elab_deferred_arch(tree_t inst, tree_t entity,
                                 const elab_ctx_t *ctx)
{
   // The architecture given in the instantiation statement had not been
   // analysed when the statement was

   ident_t name = tree_ident2(inst), ename = tree_ident(entity);
   if (tree_class(inst) != C_ENTITY)
      return NULL;

   ident_t simple = ident_rfrom(name, '-');
   if (simple == name || is_partial_extended_id(simple))
      return NULL;   // No architecture or part of an extended identifier

   lib_t lib = elab_find_lib(ename, ctx);
   ident_t qual =
      ident_prefix(ident_prefix(lib_name(lib), ident_rfrom(ename, '.'), '.'),
                   simple, '-');

   tree_t arch = lib_get(lib, qual);
   if (arch == NULL || tree_kind(arch) != T_ARCH)
      fatal_at(tree_loc(inst), "architecture %pI not found in library %s",
               qual, istr(lib_name(lib)));

   return arch;
}

static uint32_t elab_hash_vhdl_generic(tree_t g, tree_t value)
{
   uint32_t h = ident_hash(tree_ident(g));

   switch (tree_class(g)) {
   case C_TYPE:
      h ^= (uintptr_t)tree_type(value);
      break;
   case C_FUNCTION:
   case C_PROCEDURE:
   case C_PACKAGE:
      h ^= (uintptr_t)tree_ref(value);
      break;
   case C_CONSTANT:
      // Only literal values are folded so instances with different
      // non-literal generic maps can be reused
      switch (tree_kind(value)) {
      case T_REF:
         {
            tree_t decl = tree_ref(value);
            if (tree_kind(decl) == T_ENUM_LIT)
               h ^= knuth_hash(tree_pos(decl));
         }
         break;
      case T_LITERAL:
         switch (tree_subkind(value)) {
         case L_PHYSICAL:
            h ^= ident_hash(tree_ident(value));
            // Fall-through
         case L_INT:
            h ^= mix_bits_64(tree_ival(value));
            break;
         case L_REAL:
            h ^= mix_bits_64(FLOAT_BITS(tree_dval(value)));
            break;
         default:
            should_not_reach_here();
         }
         break;
      default:
         break;
      }
      break;
   default:
      should_not_reach_here();
   }

   return h;
}

static uint32_t elab_hash_vhdl_inst(tree_t t)
{
   uint32_t h = 0;

   switch (tree_kind(t)) {
   case T_SPEC:
      {
         if (tree_has_value(t)) {
            tree_t bind = tree_value(t);
            h ^= elab_hash_vhdl_inst(bind);

            // Mapping of component to entity ports is significant
            const int nparams = tree_params(bind);
            for (int i = 0; i < nparams; i++) {
               tree_t m = tree_param(bind, i);
               if (tree_subkind(m) == P_POS) {
                  tree_t value = tree_value(m);
                  if (tree_kind(value) == T_REF)
                     h ^= (uintptr_t)tree_ref(value);
                  else
                     h ^= (uintptr_t)value;
               }
               else
                  h ^= (uintptr_t)m;   // Ignore for now
            }
         }

         if (tree_decls(t) > 0)
            h ^= (uintptr_t)t;   // Ignore for now
      }
      break;
   case T_INSTANCE:
      if (tree_has_spec(t))
         h ^= elab_hash_vhdl_inst(tree_spec(t));
      // Fall-through
   case T_BINDING:
      {
         tree_t unit = tree_ref(t), ent = primary_unit_of(unit);
         h ^= mix_bits_64((uintptr_t)unit);

         const int ngenmaps = tree_genmaps(t);
         for (int i = 0; i < ngenmaps; i++) {
            tree_t m = tree_genmap(t, i);
            assert(tree_subkind(m) == P_POS);

            h ^= elab_hash_vhdl_generic(tree_generic(ent, i), tree_value(m));
         }
      }
      break;
   default:
      should_not_reach_here();
   }

   return h;
}

static uint32_t elab_hash_inst(const void *key)
{
   tree_t t = tree_from_object((object_t *)key);
   if (t != NULL)
      return elab_hash_vhdl_inst(t);

   vlog_node_t v = vlog_from_object((object_t *)key);
   if (v != NULL) {
      assert(vlog_kind(v) == V_INST_LIST);

      uint32_t h = ident_hash(vlog_ident(v));

      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++)
         h ^= vlog_hash_node(vlog_param(v, i));

      return h;
   }

   should_not_reach_here();
}

static bool elab_cmp_vhdl_generic(tree_t g, tree_t a, tree_t b)
{
   switch (tree_class(g)) {
   case C_CONSTANT:
      return (!is_literal(a) && !is_literal(b)) || same_tree(a, b);
   case C_TYPE:
      return type_strict_eq(tree_type(a), tree_type(b));
   case C_FUNCTION:
   case C_PROCEDURE:
   case C_PACKAGE:
      return tree_ref(a) == tree_ref(b);
   default:
      should_not_reach_here();
   }
}

static bool elab_cmp_vhdl_inst(tree_t a, tree_t b)
{
   const tree_kind_t kind = tree_kind(a);
   if (kind != tree_kind(b))
      return false;

   switch (kind) {
   case T_SPEC:
      {
         tree_t a_bind = tree_has_value(a) ? tree_value(a) : NULL;
         tree_t b_bind = tree_has_value(b) ? tree_value(b) : NULL;

         if (a_bind != NULL && b_bind != NULL) {
            if (!elab_cmp_vhdl_inst(a_bind, b_bind))
               return false;

            const int nparams = tree_params(a_bind);
            if (tree_params(b_bind) != nparams)
               return false;

            for (int i = 0; i < nparams; i++) {
               tree_t ma = tree_param(a_bind, i);
               tree_t mb = tree_param(b_bind, i);

               if (tree_subkind(ma) != P_POS || tree_subkind(mb) != P_POS)
                  return false;

               tree_t a_value = tree_value(ma);
               tree_t b_value = tree_value(mb);

               if (tree_kind(a_value) != T_REF || tree_kind(b_value) != T_REF)
                  return false;
               else if (tree_ref(a_value) != tree_ref(b_value))
                  return false;
            }
         }
         else if (a_bind != NULL || b_bind != NULL)
            return false;

         if (tree_decls(a) > 0 || tree_decls(b) > 0)
            return false;

         return true;
      }
   case T_INSTANCE:
      {
         tree_t a_spec = tree_has_spec(a) ? tree_spec(a) : NULL;
         tree_t b_spec = tree_has_spec(b) ? tree_spec(b) : NULL;

         if (a_spec != NULL && b_spec != NULL) {
            if (!elab_cmp_vhdl_inst(tree_spec(a), tree_spec(b)))
               return false;
         }
         else if (a_spec != NULL || b_spec != NULL)
            return false;
      }
      // Fall-through
   case T_BINDING:
      {
         tree_t unit = tree_ref(a), ent = primary_unit_of(unit);
         if (tree_ref(b) != unit)
            return false;

         const int ngenmaps = tree_genmaps(a);
         if (tree_genmaps(b) != ngenmaps)
            return false;

         for (int i = 0; i < ngenmaps; i++) {
            tree_t ma = tree_genmap(a, i);
            tree_t mb = tree_genmap(b, i);

            assert(tree_subkind(ma) == P_POS);
            assert(tree_subkind(mb) == P_POS);

            tree_t a = tree_value(ma);
            tree_t b = tree_value(mb);

            if (!elab_cmp_vhdl_generic(tree_generic(ent, i), a, b))
               return false;
         }

         return true;
      }
   default:
      should_not_reach_here();
   }
}

static bool elab_cmp_inst(const void *a, const void *b)
{
   tree_t ta = tree_from_object((object_t *)a);
   tree_t tb = tree_from_object((object_t *)b);
   if (ta != NULL && tb != NULL)
      return elab_cmp_vhdl_inst(ta, tb);

   vlog_node_t va = vlog_from_object((object_t *)a);
   vlog_node_t vb = vlog_from_object((object_t *)b);
   if (va != NULL && vb != NULL) {
      assert(vlog_kind(va) == V_INST_LIST);
      assert(vlog_kind(vb) == V_INST_LIST);

      if (vlog_ident(va) != vlog_ident(vb))
         return false;

      const int nparams = vlog_params(va);
      if (vlog_params(vb) != nparams)
         return false;

      for (int i = 0; i < nparams; i++) {
         if (!vlog_equal_node(vlog_param(va, i), vlog_param(vb, i)))
            return false;
      }

      return true;
   }

   return false;
}

static mod_cache_t *elab_cached_module(object_t *obj, const elab_ctx_t *ctx)
{
   mod_cache_t *mc = hash_get(ctx->modcache, obj);
   if (mc != NULL)
      return mc;

   mc = pool_calloc(ctx->pool, sizeof(mod_cache_t));
   mc->object    = obj;
   mc->instances = ghash_new(4, elab_hash_inst, elab_cmp_inst);

   hash_put(ctx->modcache, obj, mc);
   return mc;
}

static elab_block_t *elab_cached_block(vlog_node_t v, const elab_ctx_t *ctx)
{
   if (!ctx->shared)
      return NULL;

   // The same object can be part of different copies of a module
   elab_block_t *head = hash_get(ctx->blockcache, v);
   for (elab_block_t *it = head; it != NULL; it = it->next) {
      if (it->parent == ctx->cloned)
         return it;
   }

   return NULL;
}

static elab_block_t *elab_cache_block(vlog_node_t v, const elab_ctx_t *ctx)
{
   elab_block_t *eb = pool_calloc(ctx->pool, sizeof(elab_block_t));
   eb->parent = ctx->cloned;
   eb->next   = hash_get(ctx->blockcache, v);

   hash_put(ctx->blockcache, v, eb);
   return eb;
}

static bool elab_synth_binding_cb(lib_t lib, void *__ctx)
{
   synth_binding_params_t *params = __ctx;

   ident_t name = ident_prefix(lib_name(lib), tree_ident(params->comp), '.');
   object_t *obj = lib_get_generic(lib, name, NULL);

   *(params->mod) = vlog_from_object(obj);
   *(params->result) = tree_from_object(obj);
   params->lib = lib;

   return obj == NULL;
}

static bool elab_find_module_cb(lib_t lib, void *__ctx)
{
   find_module_params_t *params = __ctx;

   ident_t qual = lib_vlog_name(lib, params->name);
   params->result = lib_get_generic(lib, qual, NULL);

   return params->result == NULL;
}

static tree_t elab_to_vhdl(type_t from, type_t to)
{
   static struct {
      const verilog_type_t from_id;
      const ieee_type_t    to_id;
      const char *const    func;
      type_t               from;
      type_t               to;
      tree_t               decl;
   } table[] = {
      { VERILOG_LOGIC, IEEE_STD_LOGIC, "NVC.VERILOG.TO_VHDL(" T_LOGIC ")U" },
      { VERILOG_NET_VALUE, IEEE_STD_LOGIC,
        "NVC.VERILOG.TO_VHDL(" T_NET_VALUE ")U" },
      { VERILOG_WIRE_ARRAY, IEEE_STD_ULOGIC_VECTOR,
        "NVC.VERILOG.TO_VHDL(" T_WIRE_ARRAY ")Y" },
      { VERILOG_WIRE_ARRAY, IEEE_STD_LOGIC_VECTOR,
        "NVC.VERILOG.TO_VHDL(" T_WIRE_ARRAY ")Y" },
      { VERILOG_LOGIC_ARRAY, IEEE_STD_ULOGIC_VECTOR,
        "NVC.VERILOG.TO_VHDL(" T_LOGIC_ARRAY ")Y" },
      { VERILOG_LOGIC_ARRAY, IEEE_STD_LOGIC_VECTOR,
        "NVC.VERILOG.TO_VHDL(" T_LOGIC_ARRAY ")Y" },
   };

   INIT_ONCE({
         for (int i = 0; i < ARRAY_LEN(table); i++) {
            table[i].from = verilog_type(table[i].from_id);
            table[i].to   = ieee_type(table[i].to_id);
            table[i].decl = verilog_func(ident_new(table[i].func));
         }
      });

   for (int i = 0; i < ARRAY_LEN(table); i++) {
      if (type_eq(table[i].from, from) && type_eq(table[i].to, to))
         return table[i].decl;
   }

   return NULL;
}

static tree_t elab_to_verilog(type_t from, type_t to)
{
   static struct {
      const ieee_type_t    from_id;
      const verilog_type_t to_id;
      const char *const    func;
      type_t               from;
      type_t               to;
      tree_t               decl;
   } table[] = {
      { IEEE_STD_ULOGIC, VERILOG_LOGIC, "NVC.VERILOG.TO_VERILOG(U)" T_LOGIC },
      { IEEE_STD_ULOGIC, VERILOG_NET_VALUE,
        "NVC.VERILOG.TO_VERILOG(U)" T_NET_VALUE },
      { IEEE_STD_ULOGIC_VECTOR, VERILOG_LOGIC_ARRAY,
        "NVC.VERILOG.TO_VERILOG(Y)" T_LOGIC_ARRAY },
      { IEEE_STD_LOGIC_VECTOR, VERILOG_LOGIC_ARRAY,
        "NVC.VERILOG.TO_VERILOG(Y)" T_LOGIC_ARRAY },
      { IEEE_STD_ULOGIC_VECTOR, VERILOG_WIRE_ARRAY,
        "NVC.VERILOG.TO_VERILOG(Y)" T_NET_ARRAY },
      { IEEE_STD_LOGIC_VECTOR, VERILOG_WIRE_ARRAY,
        "NVC.VERILOG.TO_VERILOG(Y)" T_NET_ARRAY },
   };

   INIT_ONCE({
         for (int i = 0; i < ARRAY_LEN(table); i++) {
           table[i].from = ieee_type(table[i].from_id);
           table[i].to   = verilog_type(table[i].to_id);
           table[i].decl = verilog_func(ident_new(table[i].func));
         }
      });

   for (int i = 0; i < ARRAY_LEN(table); i++) {
      if (type_eq(table[i].from, from) && type_eq(table[i].to, to))
         return table[i].decl;
   }

   return NULL;
}

static tree_t elab_mixed_binding(tree_t comp, const elab_instance_t *ei)
{
   assert(tree_kind(comp) == T_COMPONENT);

   tree_t bind = tree_new(T_BINDING);
   tree_set_ident(bind, tree_ident(ei->wrap));
   tree_set_loc(bind, tree_loc(comp));
   tree_set_ref(bind, ei->wrap);
   tree_set_class(bind, C_ENTITY);

   const int vhdl_nports = tree_ports(comp);
   const int vlog_nports = vlog_ports(ei->body);

   LOCAL_BIT_MASK have;
   mask_init(&have, vhdl_nports);

   bool have_named = false;
   for (int i = 0; i < vlog_nports; i++) {
      vlog_node_t ref = vlog_port(ei->body, i);
      assert(vlog_kind(ref) == V_REF);

      vlog_node_t mport = vlog_ref(ref);
      assert(vlog_kind(mport) == V_PORT_DECL);

      ident_t name = vlog_ident2(mport);

      tree_t vport = tree_port(ei->block, i);
      assert(tree_ident(vport) == vlog_ident(mport));

      tree_t cport = NULL;
      for (int j = 0; j < vhdl_nports; j++) {
         tree_t pj = tree_port(comp, j);
         if (ident_casecmp(tree_ident(pj), name)) {
            cport = pj;
            mask_set(&have, j);
            break;
         }
      }

      if (cport == NULL) {
         error_at(tree_loc(comp), "missing matching VHDL port declaration for "
                  "Verilog port %pQ in component %pI", vlog_ident(mport),
                  tree_ident(comp));
         return NULL;
      }

      const v_port_kind_t mdir = vlog_subkind(mport);
      const port_mode_t cdir = tree_subkind(cport);

      if (mdir != V_PORT_INPUT && mdir != V_PORT_OUTPUT) {
         error_at(tree_loc(cport), "only input and output ports are supported "
                  "for mixed language instantiation");
         return NULL;
      }
      else if (!(mdir == V_PORT_INPUT && cdir == PORT_IN)
               && !(mdir == V_PORT_OUTPUT && cdir == PORT_OUT)) {
         error_at(tree_loc(cport), "VHDL port direction %s does not match "
                  "corresponding Verilog port %pQ which is declared as %s",
                  port_mode_str(cdir), vlog_ident(mport),
                  mdir == V_PORT_INPUT ? "input" : "output");
         return NULL;
      }

      type_t btype = tree_type(cport);
      type_t vtype = tree_type(vport);

      tree_t conv = tree_new(T_CONV_FUNC);
      tree_set_loc(conv, tree_loc(cport));

      if (mdir == V_PORT_INPUT) {
         tree_t func = elab_to_verilog(btype, vtype);
         if (func == NULL) {
            error_at(tree_loc(cport), "cannot connect VHDL signal with type "
                     "%pT to Verilog input port %pQ", btype,
                     vlog_ident(mport));
            return NULL;
         }

         tree_set_ref(conv, func);
         tree_set_ident(conv, tree_ident(func));
         tree_set_type(conv, type_result(tree_type(func)));
         tree_set_value(conv, make_ref(cport));

         if (have_named)
            add_param(bind, conv, P_NAMED, make_ref(vport));
         else
            add_param(bind, conv, P_POS, NULL);
      }
      else {
         tree_t func = elab_to_vhdl(vtype, btype);
         if (func == NULL) {
            error_at(tree_loc(cport), "cannot connect VHDL signal with type "
                     "%pT to Verilog output port %pQ", btype,
                     vlog_ident(mport));
            return NULL;
         }

         tree_set_ref(conv, func);
         tree_set_ident(conv, tree_ident(func));
         tree_set_type(conv, type_result(tree_type(func)));
         tree_set_value(conv, make_ref(vport));

         add_param(bind, make_ref(cport), P_NAMED, conv);
         have_named = true;
      }
   }

   for (int i = 0; i < vhdl_nports; i++) {
      if (!mask_test(&have, i)) {
         tree_t p = tree_port(comp, i);
         diag_t *d = diag_new(DIAG_ERROR, tree_loc(p));
         diag_printf(d, "port %pI not found in Verilog module %pQ",
                     tree_ident(p), vlog_ident2(ei->body));
         diag_emit(d);
      }
   }

   return bind;
}

static tree_t elab_default_binding(tree_t inst, vlog_node_t *mod,
                                   const elab_ctx_t *ctx)
{
   // Default binding indication is described in LRM 93 section 5.2.2

   tree_t comp = tree_ref(inst);

   ident_t full_i = tree_ident(comp);
   ident_t lib_i = ident_until(full_i, '.');

   lib_t lib = NULL;
   bool synth_binding = true;
   if (lib_i == full_i) {
      lib    = ctx->library;
      full_i = ident_prefix(lib_name(lib), full_i, '.');
   }
   else {
      synth_binding = false;
      lib = elab_find_lib(lib_i, ctx);

      // Strip out the component package name, if any
      full_i = ident_prefix(lib_i, ident_rfrom(full_i, '.'), '.');
   }

   object_t *obj = lib_get_generic(lib, full_i, NULL);

   if ((*mod = vlog_from_object(obj)) != NULL)
      return NULL;  // Verilog binding handled separately

   tree_t entity = tree_from_object(obj);
   lib_t entity_lib = lib;

   if (entity == NULL && synth_binding) {
      // This is not correct according to the LRM but matches the
      // behaviour of many synthesis tools
      synth_binding_params_t params = {
         .comp     = comp,
         .result   = &entity,
         .mod      = mod
      };
      lib_for_all(elab_synth_binding_cb, &params);

      if (*mod != NULL)
         return NULL;

      entity_lib = params.lib;
   }

   if (entity == NULL) {
      warn_at(tree_loc(inst), "cannot find entity for component %pI "
              "without binding indication", tree_ident(comp));
      return NULL;
   }

   tree_t arch = elab_pick_arch(entity, entity_lib, tree_loc(comp), ctx);

   // Check entity is compatible with component declaration

   tree_t bind = tree_new(T_BINDING);
   tree_set_ident(bind, tree_ident(arch));
   tree_set_loc(bind, tree_loc(arch));
   tree_set_ref(bind, arch);
   tree_set_class(bind, C_ENTITY);

   const int c_ngenerics = tree_generics(comp);
   const int e_ngenerics = tree_generics(entity);

   const int ngenmaps = tree_genmaps(inst);

   LOCAL_BIT_MASK ghave;
   mask_init(&ghave, c_ngenerics);
   mask_setall(&ghave);

   for (int i = 0; i < e_ngenerics; i++) {
      tree_t eg = tree_generic(entity, i);
      tree_flags_t flags = tree_flags(eg);

      tree_t match = NULL;
      int j = 0;
      for (; j < c_ngenerics; j++) {
         tree_t cg = tree_generic(comp, j);
         if (ident_casecmp(tree_ident(eg), tree_ident(cg))) {
            match = cg;
            mask_clear(&ghave, j);
            break;
         }
      }

      tree_t value = NULL;
      if (match != NULL) {
         const class_t class = tree_class(eg);

         if (class != tree_class(match)) {
            diag_t *d = diag_new(DIAG_ERROR, tree_loc(inst));
            diag_printf(d, "generic %pI in component %pI has class %s which is "
                        "incompatible with class %s in entity %pI",
                        tree_ident(match), tree_ident(comp),
                        class_str(tree_class(match)), class_str(class),
                        tree_ident(entity));
            diag_hint(d, tree_loc(match), "declaration of generic %pI in "
                      "component", tree_ident(match));
            diag_hint(d, tree_loc(eg), "declaration of generic %pI in entity",
                      tree_ident(eg));
            diag_emit(d);
            return NULL;
         }
         else if (class == C_PACKAGE) {
            value = tree_new(T_REF);
            tree_set_ident(value, tree_ident(match));
            tree_set_ref(value, match);
         }
         else {
            type_t ctype = tree_type(match);
            type_t etype = tree_type(eg);
            if (!type_eq(ctype, etype)) {
               diag_t *d = diag_new(DIAG_ERROR, tree_loc(inst));
               diag_printf(d, "generic %pI in component %pI has type %pT "
                           "which is incompatible with type %pT in entity %pI",
                           tree_ident(match), tree_ident(comp), ctype, etype,
                           tree_ident(entity));
               diag_hint(d, tree_loc(match), "declaration of generic %pI in "
                         "component", tree_ident(match));
               diag_hint(d, tree_loc(eg), "declaration of generic %pI in "
                         "entity", tree_ident(eg));
               diag_emit(d);
               return NULL;
            }

            if (j < ngenmaps) {
               tree_t map = tree_genmap(inst, j);
               assert(tree_subkind(map) == P_POS);
               assert(tree_pos(map) == j);

               tree_t expr = tree_value(map);
               if (tree_kind(expr) == T_OPEN) {
                  if (flags & TREE_F_VITAL)
                     value = vital_override_generic(eg);

                  if (value == NULL && tree_has_value(match)) {
                     expr = tree_value(match);
                     if (is_literal(expr))
                        value = expr;
                  }
               }
            }

            if (value == NULL)
               value = make_ref(match);
         }
      }
      else if (tree_has_value(eg) && tree_class(eg) != C_PACKAGE) {
         tree_t def = tree_value(eg);
         if (is_literal(def))
            value = def;
         else {
            tree_t open = tree_new(T_OPEN);
            tree_set_loc(open, tree_loc(eg));
            tree_set_type(open, tree_type(eg));

            value = open;
         }
      }
      else {
         diag_t *d = diag_new(DIAG_ERROR, tree_loc(inst));
         diag_printf(d, "generic %pI in entity %pI without a default value "
                     "has no corresponding generic in component %pI",
                     tree_ident(eg), tree_ident(entity), tree_ident(comp));
         diag_hint(d, tree_loc(eg), "declaration of generic %pI in entity",
                   tree_ident(eg));
         diag_emit(d);
         return NULL;
      }

      tree_t map = tree_new(T_PARAM);
      tree_set_loc(map, tree_loc(inst));
      tree_set_value(map, value);
      tree_set_subkind(map, P_POS);
      tree_set_pos(map, i);

      tree_add_genmap(bind, map);
   }

   const ssize_t gmissing = mask_ffs(&ghave);
   if (gmissing != -1) {
      tree_t g = tree_generic(comp, gmissing);
      diag_t *d = diag_new(DIAG_ERROR, tree_loc(g));
      diag_printf(d, "generic %pI not found in entity %pI",
                  tree_ident(g), tree_ident(entity));
      diag_hint(d, tree_loc(inst), "while elaborating default binding for %pI",
                tree_ident(inst));
      diag_emit(d);
      return NULL;
   }

   const int c_nports = tree_ports(comp);
   const int e_nports = tree_ports(entity);

   LOCAL_BIT_MASK phave;
   mask_init(&phave, c_nports);
   mask_setall(&phave);

   for (int i = 0; i < e_nports; i++) {
      tree_t ep = tree_port(entity, i);

      tree_t match = NULL;
      for (int j = 0; j < c_nports; j++) {
         tree_t cp = tree_port(comp, j);
         if (ident_casecmp(tree_ident(ep), tree_ident(cp))) {
            match = cp;
            mask_clear(&phave, j);
            break;
         }
      }

      tree_t value;
      if (match != NULL) {
         type_t ctype = tree_type(match);
         type_t etype = tree_type(ep);
         if (!type_eq(ctype, etype)) {
            diag_t *d = diag_new(DIAG_ERROR, tree_loc(inst));
            diag_printf(d, "port %pI in component %pI has type %pT which "
                        "is incompatible with type %pT in entity %pI",
                        tree_ident(match), tree_ident(comp), ctype, etype,
                        tree_ident(entity));
            diag_hint(d, tree_loc(match), "declaration of port %pI in "
                      "component", tree_ident(match));
            diag_hint(d, tree_loc(ep), "declaration of port %pI in entity",
                      tree_ident(ep));
            diag_emit(d);
            return NULL;
         }

         value = make_ref(match);
      }
      else {
         const bool open_ok =
            tree_has_value(ep)
            || (tree_subkind(ep) == PORT_OUT
                && !type_is_unconstrained(tree_type(ep)));

          if (open_ok) {
             tree_t open = tree_new(T_OPEN);
             tree_set_loc(open, tree_loc(ep));
             tree_set_type(open, tree_type(ep));

             value = open;
          }
          else {
            diag_t *d = diag_new(DIAG_ERROR, tree_loc(inst));
            diag_printf(d, "port %pI in entity %pI without a default value "
                        "has no corresponding port in component %pI",
                        tree_ident(ep), tree_ident(entity), tree_ident(comp));
            diag_hint(d, tree_loc(ep), "port %pI declared here",
                      tree_ident(ep));
            diag_emit(d);
            return NULL;
         }
      }

      add_param(bind, value, P_POS, NULL);
   }

   const ssize_t pmissing = mask_ffs(&phave);
   if (pmissing != -1) {
      tree_t p = tree_port(comp, pmissing);
      diag_t *d = diag_new(DIAG_ERROR, tree_loc(p));
      diag_printf(d, "port %pI not found in entity %pI",
                  tree_ident(p), tree_ident(entity));
      diag_hint(d, tree_loc(inst), "while elaborating default binding for %pI",
                tree_ident(inst));
      diag_emit(d);
      return NULL;
   }

   return bind;
}

static void elab_write_generic(text_buf_t *tb, tree_t value)
{
   switch (tree_kind(value)) {
   case T_LITERAL:
      switch (tree_subkind(value)) {
      case L_INT:  tb_printf(tb, "%"PRIi64, tree_ival(value)); break;
      case L_REAL: tb_printf(tb, "%lf", tree_dval(value)); break;
      case L_PHYSICAL:
         tb_printf(tb, "%"PRIi64" %pI", tree_ival(value),
                   tree_ident(value));
         break;
      }
      break;
   case T_STRING:
      {
         tb_printf(tb, "\"");
         const int nchars = tree_chars(value);
         for (int i = 0; i < nchars; i++)
            tb_append(tb, ident_char(tree_ident(tree_char(value, i)), 1));
         tb_printf(tb, "\"");
      }
      break;
   case T_AGGREGATE:
      {
         tb_append(tb, '(');
         const int nassocs = tree_assocs(value);
         for (int i = 0; i < nassocs; i++) {
            if (i > 0) tb_cat(tb, ", ");
            elab_write_generic(tb, tree_value(tree_assoc(value, i)));
         }
         tb_append(tb, ')');
      }
      break;
   case T_REF:
      if (is_subprogram(tree_ref(value)))
         tb_printf(tb, "%pT", tree_type(value));
      else
         tb_printf(tb, "%pI", tree_ident(value));
      break;
   case T_TYPE_CONV:
   case T_QUALIFIED:
      elab_write_generic(tb, tree_value(value));
      break;
   case T_TYPE_REF:
      tb_printf(tb, "%pT", tree_type(value));
      break;
   case T_OPEN:
      tb_cat(tb, "OPEN");
      break;
   default:
      tb_printf(tb, "...");
      DEBUG_ONLY(tb_cat(tb, tree_kind_str(tree_kind(value))));
   }
}

static void elab_hint_fn(diag_t *d, void *arg)
{
   tree_t t = arg;

   diag_hint(d, tree_loc(t), "while elaborating instance %pI",
             tree_ident(t));

   tree_t unit = tree_ref(t);
   const tree_kind_t kind = tree_kind(unit);
   if (kind == T_CONFIGURATION || kind == T_ARCH)
      unit = tree_primary(unit);

   const int ngenerics = tree_genmaps(t);
   for (int i = 0; i < ngenerics; i++) {
      tree_t p = tree_genmap(t, i);
      ident_t name = NULL;
      switch (tree_subkind(p)) {
      case P_POS:
         name = tree_ident(tree_generic(unit, tree_pos(p)));
         break;
      case P_NAMED:
         name = tree_ident(tree_name(p));
         break;
      default:
         continue;
      }

      LOCAL_TEXT_BUF tb = tb_new();
      elab_write_generic(tb, tree_value(p));
      diag_hint(d, NULL, "generic %pI => %s", name, tb_get(tb));
   }
}

static bool elab_ranges_differ(type_t to, type_t from, bool *identical)
{
   // True if some values of FROM are known to be outside the range of TO

   *identical = true;

   if (type_is_generic(to) || type_is_generic(from))
      return false;

   tree_t rt = range_of(to, 0), rf = range_of(from, 0);

   if (type_is_real(to)) {
      double tlow, thigh, flow, fhigh;
      if (!folded_bounds_real(rt, &tlow, &thigh)
          || !folded_bounds_real(rf, &flow, &fhigh))
         return false;

      *identical = tlow == flow && thigh == fhigh;
      return flow < tlow || fhigh > thigh;
   }
   else {
      int64_t tlow, thigh, flow, fhigh;
      if (!folded_bounds(rt, &tlow, &thigh)
          || !folded_bounds(rf, &flow, &fhigh))
         return false;

      *identical = tlow == flow && thigh == fhigh;
      return flow < tlow || fhigh > thigh;
   }
}

static tree_t elab_checked_conv(tree_t value, type_t type)
{
   tree_t conv = tree_new(T_TYPE_CONV);
   tree_set_loc(conv, tree_loc(value));
   tree_set_type(conv, type);
   tree_set_value(conv, value);
   tree_set_flag(conv, TREE_F_PORT_CHECK);
   return conv;
}

static tree_t elab_check_port_range(tree_t port, tree_t map)
{
   // The nets of a scalar port and the signal connected to it are joined:
   // when their subtypes have different ranges the values are only checked
   // with a conversion between them.  Returns the association to use.

   type_t ftype = tree_type(port);
   if (!type_is_scalar(ftype) || tree_class(port) != C_SIGNAL)
      return map;
   else if (tree_subkind(map) == P_NAMED && tree_kind(tree_name(map)) != T_REF)
      return map;

   tree_t value = tree_value(map);
   switch (tree_kind(value)) {
   case T_REF:
   case T_ARRAY_REF:
   case T_RECORD_REF:
      break;
   default:
      return map;
   }

   tree_t ref = name_to_ref(value);
   if (ref == NULL || !tree_has_ref(ref) || class_of(ref) != C_SIGNAL)
      return map;

   type_t atype = tree_type(value);
   if (!type_is_scalar(atype))
      return map;

   const port_mode_t mode = tree_subkind(port);
   bool identical, in_check = false, out_check = false;
   switch (mode) {
   case PORT_IN:
      in_check = elab_ranges_differ(ftype, atype, &identical);
      break;
   case PORT_INOUT:
      in_check = elab_ranges_differ(ftype, atype, &identical);
      // Fall-through
   case PORT_OUT:
   case PORT_BUFFER:
      out_check = elab_ranges_differ(atype, ftype, &identical);
      break;
   default:
      return map;
   }

   if (in_check || out_check || (!identical && standard() < STD_08))
      strict_at(tree_loc(value), "subtype %pT of signal %pI does not have the "
                "same range as subtype %pT of port %pI", atype,
                tree_ident(ref), ftype, tree_ident(port));

   if (!in_check && !out_check)
      return map;

   tree_t new = tree_new(T_PARAM);
   tree_set_loc(new, tree_loc(map));

   if (mode == PORT_INOUT || in_check)
      tree_set_value(new, elab_checked_conv(value, ftype));
   else
      tree_set_value(new, value);

   if (mode == PORT_INOUT || out_check) {
      tree_set_subkind(new, P_NAMED);
      tree_set_name(new, elab_checked_conv(make_ref(port), atype));
   }
   else {
      tree_set_subkind(new, tree_subkind(map));
      if (tree_subkind(map) == P_POS)
         tree_set_pos(new, tree_pos(map));
      else
         tree_set_name(new, tree_name(map));
   }

   return new;
}

static void elab_ports(tree_t entity, tree_t bind, const elab_ctx_t *ctx)
{
   const int nports = tree_ports(entity);
   const int nparams = tree_params(bind);
   bool have_named = false;

   for (int i = 0; i < nports; i++) {
      tree_t p = tree_port(entity, i), map = NULL;
      ident_t pname = tree_ident(p);

      if (i < nparams && tree_subkind(tree_param(bind, i)) == P_POS) {
         tree_t m = tree_param(bind, i);
         assert(tree_pos(m) == i);

         map = elab_check_port_range(p, m);

         if (have_named && tree_subkind(map) == P_POS) {
            // Follows a port with a conversion
            tree_t named = tree_new(T_PARAM);
            tree_set_loc(named, tree_loc(m));
            tree_set_value(named, tree_value(map));
            tree_set_subkind(named, P_NAMED);
            tree_set_name(named, make_ref(p));
            map = named;
         }
         else if (tree_subkind(map) == P_NAMED)
            have_named = true;

         tree_add_param(ctx->out, map);
      }

      if (map == NULL) {
         for (int j = 0; j < nparams; j++) {
            tree_t m = tree_param(bind, j);
            if (tree_subkind(m) == P_NAMED) {
               tree_t name = tree_name(m), ref;
               bool is_conv = false;

               switch (tree_kind(name)) {
               case T_TYPE_CONV:
               case T_CONV_FUNC:
                  is_conv = true;
                  ref = name_to_ref(tree_value(name));
                  break;
               default:
                  ref = name_to_ref(name);
                  break;
               }
               assert(ref != NULL);

               if (!ident_casecmp(tree_ident(ref), pname))
                  continue;

               map = tree_new(T_PARAM);
               tree_set_loc(map, tree_loc(m));
               tree_set_value(map, tree_value(m));

               if (!is_conv && ref == name) {
                  tree_set_subkind(map, P_POS);
                  tree_set_pos(map, i);

                  tree_t check = elab_check_port_range(p, map);
                  if (tree_subkind(check) == P_NAMED) {
                     tree_add_param(ctx->out, check);
                     have_named = true;
                     break;
                  }

                  map = check;
               }

               tree_add_param(ctx->out, map);

               if (!have_named && !is_conv && ref == name) {
                  tree_set_subkind(map, P_POS);
                  tree_set_pos(map, i);
                  break;
               }
               else {
                  tree_set_subkind(map, P_NAMED);
                  tree_set_name(map, change_ref(tree_name(m), p));
                  have_named = true;
               }
            }
         }
      }

      if (map == NULL) {
         map = tree_new(T_PARAM);
         tree_set_loc(map, tree_loc(p));

         if (have_named) {
            tree_set_subkind(map, P_NAMED);
            tree_set_name(map, make_ref(p));
         }
         else {
            tree_set_subkind(map, P_POS);
            tree_set_pos(map, i);
         }

         tree_t open = tree_new(T_OPEN);
         tree_set_type(open, tree_type(p));
         tree_set_loc(open, tree_loc(p));

         tree_set_value(map, open);

         tree_add_param(ctx->out, map);
      }

      tree_add_port(ctx->out, p);
   }
}

static tree_t elab_parse_generic_string(tree_t generic, const char *str)
{
   type_t type = tree_type(generic);

   parsed_value_t value;
   if (!parse_value(type, str, &value))
      fatal("failed to parse \"%s\" as type %pT for generic %pI",
            str, type, tree_ident(generic));

   if (type_is_enum(type)) {
      type_t base = type_base_recur(type);
      tree_t lit = type_enum_literal(base, value.integer);

      tree_t result = tree_new(T_REF);
      tree_set_type(result, type);
      tree_set_ident(result, ident_new(str));
      tree_set_ref(result, lit);
      tree_set_loc(result, tree_loc(generic));

      return result;
   }
   else if (type_is_integer(type)) {
      tree_t result = tree_new(T_LITERAL);
      tree_set_subkind(result, L_INT);
      tree_set_type(result, type);
      tree_set_ival(result, value.integer);
      tree_set_loc(result, tree_loc(generic));

      return result;
   }
   else if (type_is_real(type)) {
      tree_t result = tree_new(T_LITERAL);
      tree_set_subkind(result, L_REAL);
      tree_set_type(result, type);
      tree_set_dval(result, value.real);
      tree_set_loc(result, tree_loc(generic));

      return result;
   }
   else if (type_is_physical(type)) {
      tree_t result = tree_new(T_LITERAL);
      tree_set_subkind(result, L_PHYSICAL);
      tree_set_type(result, type);
      tree_set_ival(result, value.integer);
      tree_set_loc(result, tree_loc(generic));
      tree_set_ident(result, tree_ident(type_unit(type_base_recur(type), 0)));

      return result;
   }
   else if (type_is_character_array(type)) {
      tree_t t = tree_new(T_STRING);
      tree_set_loc(t, tree_loc(generic));

      type_t elem = type_base_recur(type_elem(type));
      for (int i = 0; i < value.enums->count; i++) {
         tree_t lit = type_enum_literal(elem, value.enums->values[i]);

         tree_t ref = tree_new(T_REF);
         tree_set_ident(ref, tree_ident(lit));
         tree_set_ref(ref, lit);
         tree_add_char(t, ref);
      }
      free(value.enums);

      tree_set_type(t, subtype_for_string(t, type));
      return t;
   }
   else
      fatal("cannot override generic %pI of type %pT", tree_ident(generic),
            type);
}

static bool elab_override_matches(generic_list_t *it, ident_t path,
                                  ident_t legacy)
{
   if (!it->pattern)
      return ident_casecmp(it->name, path)
         || (legacy != NULL && ident_casecmp(it->name, legacy));

   LOCAL_TEXT_BUF glob = tb_new();
   tb_istr(glob, it->name);
   tb_upcase(glob);

   LOCAL_TEXT_BUF tb = tb_new();
   tb_istr(tb, path);
   tb_upcase(tb);

   // A pattern starting with "*." also matches a top-level generic
   ident_t upath = ident_new(tb_get(tb));
   const char *str = tb_get(glob);
   return ident_glob(upath, str, -1)
      || (str[0] == '*' && str[1] == '.' && ident_glob(upath, str + 2, -1));
}

static generic_list_t *elab_find_override(ident_t path, ident_t legacy,
                                          bool soft)
{
   // A full name is preferred to a pattern, otherwise the override given
   // last on the command line wins
   for (generic_list_t *it = generic_override; it; it = it->next) {
      if (it->soft == soft && !it->pattern
          && elab_override_matches(it, path, legacy))
         return it;
   }

   for (generic_list_t *it = generic_override; it; it = it->next) {
      if (it->soft == soft && it->pattern
          && elab_override_matches(it, path, legacy))
         return it;
   }

   return NULL;
}

static tree_t elab_find_generic_override(tree_t g, const elab_ctx_t *ctx)
{
   if (generic_override == NULL)
      return NULL;

   ident_t name = tree_ident(g);

   generic_list_t *it = elab_find_override(name, NULL, false);
   if (it == NULL)
      it = elab_find_override(name, NULL, true);

   if (it == NULL)
      return NULL;

   it->uses++;
   return elab_parse_generic_string(g, it->value);
}

static bool elab_is_component_scope(const elab_ctx_t *ctx)
{
   return ctx->inst != NULL && tree_kind(tree_ref(ctx->inst)) == T_COMPONENT;
}

static void elab_override_path(const elab_ctx_t *ctx, bool legacy,
                               text_buf_t *tb)
{
   // Labels of the instances, blocks and generate statements between the
   // top level and the context, or only the instance labels for the
   // older form of name
   const elab_ctx_t *parent = ctx->parent;
   if (parent == NULL || parent->parent == NULL)
      return;

   elab_override_path(parent, legacy, tb);

   const char *dotted = istr(ctx->dotted);
   const size_t plen = ident_len(parent->dotted);

   if (ctx->dotted == parent->dotted || dotted[plen] != '.')
      return;
   else if (elab_is_component_scope(parent))
      return;   // Implicit block of a component instance
   else if (legacy && ctx->inst == parent->inst)
      return;   // Block or generate statement

   tb_cat(tb, dotted + plen + 1);
   tb_append(tb, '.');
}

static bool elab_generic_is_open(tree_t g, tree_t m)
{
   // True if the generic map has no actual for the generic
   tree_t value = tree_value(m);
   return tree_kind(value) == T_OPEN
      || (tree_has_value(g) && value == tree_value(g));
}

static tree_t elab_override_instance_generics(tree_t t, const elab_ctx_t *ctx)
{
   if (generic_override == NULL)
      return t;

   LOCAL_TEXT_BUF tb = tb_new();
   LOCAL_TEXT_BUF legacy = tb_new();
   elab_override_path(ctx, false, tb);
   elab_override_path(ctx, true, legacy);

   // The instance inside a component instance has the same name
   if (!elab_is_component_scope(ctx)) {
      tb_printf(tb, "%s.", istr(tree_ident(t)));
      tb_printf(legacy, "%s.", istr(tree_ident(t)));
   }

   const size_t tblen = tb_len(tb), legacylen = tb_len(legacy);

   tree_t unit = tree_ref(t), entity = primary_unit_of(unit);

   const int ngenerics = tree_generics(entity);
   assert(tree_genmaps(t) == ngenerics);

   tree_t new = tree_new(T_INSTANCE);
   tree_set_loc(new, tree_loc(t));
   tree_set_ref(new, unit);
   tree_set_class(new, tree_class(t));
   tree_set_ident(new, tree_ident(t));
   tree_set_ident2(new, tree_ident2(t));

   for (int i = 0; i < ngenerics; i++) {
      tree_t g = tree_generic(entity, i);
      tree_t m = tree_genmap(t, i);
      assert(tree_subkind(m) == P_POS);
      assert(tree_pos(m) == i);

      tb_trim(tb, tblen);
      tb_istr(tb, tree_ident(g));
      ident_t qual = ident_new(tb_get(tb));

      tb_trim(legacy, legacylen);
      tb_istr(legacy, tree_ident(g));
      ident_t lqual = ident_new(tb_get(legacy));

      generic_list_t *it = elab_find_override(qual, lqual, false);
      if (it == NULL && elab_generic_is_open(g, m))
         it = elab_find_override(qual, lqual, true);

      if (it == NULL)
         tree_add_genmap(new, m);
      else {
         tree_t m2 = tree_new(T_PARAM);
         tree_set_subkind(m2, P_POS);
         tree_set_pos(m2, i);
         tree_set_value(m2, elab_parse_generic_string(g, it->value));

         tree_add_genmap(new, m2);

         it->uses++;
      }
   }

   const int nparams = tree_params(t);
   for (int i = 0; i < nparams; i++)
      tree_add_param(new, tree_param(t, i));

   if (tree_has_spec(t))
      tree_set_spec(new, tree_spec(t));

   return new;
}

typedef struct {
   hash_t      *generics;
   hash_t      *values;
   ident_t      path;
   const loc_t *loc;
} sdf_annotate_t;

static const char *elab_sdf_edge(sdf_edge_t edge)
{
   switch (edge) {
   case S_EDGE_POSEDGE: return "POSEDGE";
   case S_EDGE_NEGEDGE: return "NEGEDGE";
   default:             return "NOEDGE";
   }
}

static ident_t elab_sdf_port_name(const sdf_port_t *port)
{
   return sdf_normalise_path(istr(ident_rfrom(port->name, '.')));
}

static bool elab_sdf_expand(const sdf_entry_t *e, unsigned first,
                            unsigned count, int64_t *out, unsigned nout)
{
   // Expands the values of an SDF delay to the transitions of a VITAL
   // delay type, IEEE 1497 section 5.4.1 and IEEE 1076.4 section 9.3.2
   int64_t v[SDF_MAX_VALUES];
   for (unsigned i = 0; i < count; i++) {
      if (!e->values[first + i].present)
         return false;
      v[i] = e->values[first + i].value;
   }

   int64_t t[12];
   switch (count) {
   case 1:
      for (int i = 0; i < 6; i++)
         t[i] = v[0];
      break;
   case 2:
      t[0] = t[2] = t[3] = v[0];
      t[1] = t[4] = t[5] = v[1];
      break;
   case 3:
      t[0] = t[3] = v[0];
      t[1] = t[5] = v[1];
      t[2] = t[4] = v[2];
      break;
   case 6:
   case 12:
      for (unsigned i = 0; i < count; i++)
         t[i] = v[i];
      break;
   default:
      return false;
   }

   if (count != 12) {
      t[6]  = MIN(t[0], t[2]);    // 0 -> X
      t[7]  = MAX(t[0], t[3]);    // X -> 1
      t[8]  = MIN(t[1], t[4]);    // 1 -> X
      t[9]  = MAX(t[1], t[5]);    // X -> 0
      t[10] = MAX(t[2], t[4]);    // X -> Z
      t[11] = MIN(t[3], t[5]);    // Z -> X
   }

   for (unsigned i = 0; i < nout; i++)
      out[i] = t[i];

   return true;
}

static tree_t elab_sdf_time(type_t type, int64_t value, const loc_t *loc)
{
   tree_t lit = tree_new(T_LITERAL);
   tree_set_subkind(lit, L_PHYSICAL);
   tree_set_type(lit, type);
   tree_set_ival(lit, value);
   tree_set_loc(lit, loc);
   tree_set_ident(lit, tree_ident(type_unit(type_base_recur(type), 0)));
   return lit;
}

static bool elab_sdf_put(sdf_annotate_t *sa, const char *name,
                         const sdf_entry_t *e, unsigned first, unsigned count)
{
   // Sets the value of the VITAL timing generic with this name, returns
   // false if there is no such generic
   tree_t g = hash_get(sa->generics, ident_new(name));
   if (g == NULL)
      return false;

   if (e->increment) {
      warnf("SDF: INCREMENT delays are not supported, ignored for generic "
            "%s of %s", name, istr(sa->path));
      return true;
   }

   type_t type = tree_type(g);
   tree_t value = NULL;
   if (type_is_physical(type)) {
      int64_t t[12];
      if (elab_sdf_expand(e, first, count, t, 1))
         value = elab_sdf_time(type, t[0], sa->loc);
   }
   else if (type_is_array(type) && type_is_physical(type_elem(type))
            && type_const_bounds(type)) {
      int64_t length;
      if (!folded_length(range_of(type, 0), &length))
         length = 0;

      int64_t t[12];
      if ((length == 2 || length == 6 || length == 12)
          && elab_sdf_expand(e, first, count, t, length)) {
         value = tree_new(T_AGGREGATE);
         tree_set_type(value, type);
         tree_set_loc(value, sa->loc);

         type_t elem = type_elem(type);
         for (int i = 0; i < length; i++) {
            tree_t a = tree_new(T_ASSOC);
            tree_set_loc(a, sa->loc);
            tree_set_subkind(a, A_POS);
            tree_set_pos(a, i);
            tree_set_value(a, elab_sdf_time(elem, t[i], sa->loc));

            tree_add_assoc(value, a);
         }
      }
   }

   if (value == NULL)
      warnf("SDF: cannot annotate generic %s of %s with type %s", name,
            istr(sa->path), type_pp(type));
   else
      hash_put(sa->values, g, value);

   return true;
}

static void elab_sdf_missing(sdf_annotate_t *sa, const char *what,
                             const char *name)
{
   warnf("SDF: %s does not match a generic of %s (expected %s)", what,
         istr(sa->path), name);
}

static void elab_sdf_tcheck(sdf_annotate_t *sa, const char *prefix,
                            const sdf_entry_t *e, unsigned value)
{
   // Names such as tsetup_D_CLK_noedge_posedge or tsetup_D_CLK
   ident_t test = elab_sdf_port_name(&(e->ports[0]));
   ident_t ref = elab_sdf_port_name(&(e->ports[1]));

   LOCAL_TEXT_BUF tb = tb_new();
   tb_printf(tb, "%s_%s_%s", prefix, istr(test), istr(ref));
   const size_t base = tb_len(tb);
   tb_printf(tb, "_%s_%s", elab_sdf_edge(e->ports[0].edge),
             elab_sdf_edge(e->ports[1].edge));

   if (elab_sdf_put(sa, tb_get(tb), e, value, 1))
      return;

   tb_trim(tb, base);
   if (!elab_sdf_put(sa, tb_get(tb), e, value, 1))
      elab_sdf_missing(sa, "timing check", tb_get(tb));
}

static void elab_sdf_pulse(sdf_annotate_t *sa, const char *prefix,
                           const sdf_entry_t *e)
{
   // Names such as tpw_CLK_posedge or tperiod_CLK
   ident_t port = elab_sdf_port_name(&(e->ports[0]));

   LOCAL_TEXT_BUF tb = tb_new();
   tb_printf(tb, "%s_%s", prefix, istr(port));
   const size_t base = tb_len(tb);

   bool found = false;
   if (e->ports[0].edge != S_EDGE_NONE) {
      tb_printf(tb, "_%s", elab_sdf_edge(e->ports[0].edge));
      found = elab_sdf_put(sa, tb_get(tb), e, 0, 1);
   }
   else {
      tb_cat(tb, "_POSEDGE");
      found = elab_sdf_put(sa, tb_get(tb), e, 0, 1);
      tb_trim(tb, base);
      tb_cat(tb, "_NEGEDGE");
      found |= elab_sdf_put(sa, tb_get(tb), e, 0, 1);
   }

   tb_trim(tb, base);
   if (!found && !elab_sdf_put(sa, tb_get(tb), e, 0, 1))
      elab_sdf_missing(sa, "timing check", tb_get(tb));
}

static void elab_sdf_cell(sdf_annotate_t *sa, const sdf_cell_t *cell)
{
   for (int i = 0; i < cell->delays.count; i++) {
      const sdf_entry_t *e = &(cell->delays.items[i]);
      LOCAL_TEXT_BUF tb = tb_new();

      switch (e->kind) {
      case S_DELAY_IOPATH:
         if (e->cond || e->ports[0].left != SDF_NO_INDEX
             || e->ports[1].left != SDF_NO_INDEX)
            warnf("SDF: conditional or bit-select IOPATH %s %s of %s is "
                  "not supported", istr(e->ports[0].name),
                  istr(e->ports[1].name), istr(sa->path));
         else {
            tb_printf(tb, "TPD_%s_%s",
                      istr(elab_sdf_port_name(&(e->ports[0]))),
                      istr(elab_sdf_port_name(&(e->ports[1]))));
            if (!elab_sdf_put(sa, tb_get(tb), e, 0, e->nvalues))
               elab_sdf_missing(sa, "IOPATH", tb_get(tb));
         }
         break;
      case S_DELAY_PORT:
         if (e->ports[0].left != SDF_NO_INDEX)
            warnf("SDF: bit-select PORT %s of %s is not supported",
                  istr(e->ports[0].name), istr(sa->path));
         else {
            tb_printf(tb, "TIPD_%s",
                      istr(elab_sdf_port_name(&(e->ports[0]))));
            if (!elab_sdf_put(sa, tb_get(tb), e, 0, e->nvalues))
               elab_sdf_missing(sa, "PORT or INTERCONNECT", tb_get(tb));
         }
         break;
      default:
         break;
      }
   }

   for (int i = 0; i < cell->tchecks.count; i++) {
      const sdf_entry_t *e = &(cell->tchecks.items[i]);
      switch (e->kind) {
      case S_TCHECK_SETUP:
         elab_sdf_tcheck(sa, "TSETUP", e, 0);
         break;
      case S_TCHECK_HOLD:
         elab_sdf_tcheck(sa, "THOLD", e, 0);
         break;
      case S_TCHECK_SETUPHOLD:
         elab_sdf_tcheck(sa, "TSETUP", e, 0);
         elab_sdf_tcheck(sa, "THOLD", e, 1);
         break;
      case S_TCHECK_RECOVERY:
         elab_sdf_tcheck(sa, "TRECOVERY", e, 0);
         break;
      case S_TCHECK_REMOVAL:
         elab_sdf_tcheck(sa, "TREMOVAL", e, 0);
         break;
      case S_TCHECK_RECREM:
         elab_sdf_tcheck(sa, "TRECOVERY", e, 0);
         elab_sdf_tcheck(sa, "TREMOVAL", e, 1);
         break;
      case S_TCHECK_WIDTH:
         elab_sdf_pulse(sa, "TPW", e);
         break;
      case S_TCHECK_PERIOD:
         elab_sdf_pulse(sa, "TPERIOD", e);
         break;
      case S_TCHECK_SKEW:
         elab_sdf_tcheck(sa, "TSKEW", e, 0);
         break;
      default:
         warnf("SDF: timing check kind %d of %s is not supported", e->kind,
               istr(sa->path));
         break;
      }
   }
}

static bool elab_sdf_relative(const sdf_file_t *sdf, ident_t path,
                              ident_t *rel)
{
   // Path of the instance relative to the region of the SDF file, NULL
   // for the region itself, false if the instance is outside it
   if (sdf->scope == NULL) {
      *rel = path;
      return true;
   }

   const char *str = path ? istr(path) : "";
   for (const char *scope = istr(sdf->scope); scope; ) {
      const size_t len = strlen(scope);
      if (strncmp(str, scope, len) == 0) {
         if (str[len] == '\0') {
            *rel = NULL;
            return true;
         }
         else if (str[len] == '.') {
            *rel = ident_new(str + len + 1);
            return true;
         }
      }

      // The first name may be the top level
      scope = strchr(scope, '.');
      if (scope != NULL)
         scope++;
   }

   return false;
}

static int elab_sdf_cells(const elab_ctx_t *ctx, ident_t path,
                          ident_t celltype, sdf_cell_t **cells, int max)
{
   // Cells of the SDF files for an instance with this path and cell type
   int ncells = 0;
   for (const sdf_file_t *sdf = ctx->sdf; sdf; sdf = sdf->next) {
      ident_t rel;
      if (!elab_sdf_relative(sdf, path, &rel))
         continue;

      sdf_cell_t *c1 = sdf_find_celltype((sdf_file_t *)sdf, celltype);
      sdf_cell_t *c2 = sdf_find_cell((sdf_file_t *)sdf, rel);

      if (c1 != NULL && ncells < max) {
         cells[ncells++] = c1;
         c1->uses++;
      }
      if (c2 != NULL && ncells < max) {
         cells[ncells++] = c2;
         c2->uses++;
      }
   }

   return ncells;
}

static ident_t elab_sdf_instance_path(const elab_ctx_t *ctx)
{
   LOCAL_TEXT_BUF tb = tb_new();
   elab_override_path(ctx, false, tb);
   if (tb_len(tb) == 0)
      return NULL;

   tb_trim(tb, tb_len(tb) - 1);
   return sdf_normalise_path(tb_get(tb));
}

static hash_t *elab_sdf_annotations(tree_t entity, ident_t path,
                                    const elab_ctx_t *ctx)
{
   // Values of VITAL timing generics from the SDF files for an instance
   const int ngenerics = tree_generics(entity);

   sdf_annotate_t sa = {
      .path   = path ?: ident_new("the top level"),
      .loc    = tree_loc(entity),
   };

   sdf_cell_t *cells[16];
   const int ncells = elab_sdf_cells(ctx, path,
                                     ident_rfrom(tree_ident(entity), '.'),
                                     cells, ARRAY_LEN(cells));

   for (int i = 0; i < ncells; i++) {
      if (sa.generics == NULL) {
         sa.generics = hash_new(ngenerics * 2);
         sa.values = hash_new(16);
         for (int j = 0; j < ngenerics; j++) {
            tree_t g = tree_generic(entity, j);
            hash_put(sa.generics, tree_ident(g), g);
         }
      }

      elab_sdf_cell(&sa, cells[i]);
   }

   if (sa.generics != NULL)
      hash_free(sa.generics);

   return sa.values;
}

static tree_t elab_sdf_instance_generics(tree_t t, const elab_ctx_t *ctx)
{
   // Like a generic override, the instance is replaced by one with the
   // values from the SDF files as actuals of the timing generics
   if (ctx->sdf == NULL)
      return t;

   tree_t unit = tree_ref(t), entity = primary_unit_of(unit);

   const int ngenerics = tree_generics(entity);
   if (ngenerics == 0)
      return t;

   LOCAL_TEXT_BUF tb = tb_new();
   elab_override_path(ctx, false, tb);

   // The instance inside a component instance has the same name
   if (!elab_is_component_scope(ctx))
      tb_istr(tb, tree_ident(t));
   else if (tb_len(tb) > 0)
      tb_trim(tb, tb_len(tb) - 1);

   ident_t path = tb_len(tb) > 0 ? sdf_normalise_path(tb_get(tb)) : NULL;

   hash_t *values = elab_sdf_annotations(entity, path, ctx);
   if (values == NULL)
      return t;

   assert(tree_genmaps(t) == ngenerics);

   tree_t new = tree_new(T_INSTANCE);
   tree_set_loc(new, tree_loc(t));
   tree_set_ref(new, unit);
   tree_set_class(new, tree_class(t));
   tree_set_ident(new, tree_ident(t));
   tree_set_ident2(new, tree_ident2(t));

   for (int i = 0; i < ngenerics; i++) {
      tree_t g = tree_generic(entity, i);
      tree_t m = tree_genmap(t, i), value = hash_get(values, g);

      if (value == NULL)
         tree_add_genmap(new, m);
      else {
         tree_t m2 = tree_new(T_PARAM);
         tree_set_loc(m2, tree_loc(m));
         tree_set_subkind(m2, P_POS);
         tree_set_pos(m2, i);
         tree_set_value(m2, value);

         tree_add_genmap(new, m2);
      }
   }

   const int nparams = tree_params(t);
   for (int i = 0; i < nparams; i++)
      tree_add_param(new, tree_param(t, i));

   if (tree_has_spec(t))
      tree_set_spec(new, tree_spec(t));

   hash_free(values);
   return new;
}

static void elab_generics(tree_t entity, tree_t bind, elab_ctx_t *ctx)
{
   const int ngenerics = tree_generics(entity);
   const int ngenmaps = tree_genmaps(bind);

   for (int i = 0; i < ngenerics; i++) {
      tree_t g = tree_generic(entity, i);
      tree_add_generic(ctx->out, g);

      if (i < ngenmaps) {
         tree_t map = tree_genmap(bind, i);
         assert(tree_subkind(map) == P_POS);
         assert(tree_pos(map) == i);

         if (tree_kind(tree_value(map)) != T_OPEN) {
            tree_add_genmap(ctx->out, map);
            continue;
         }
      }

      tree_t value = NULL;
      if (tree_flags(g) & TREE_F_VITAL)
         value = vital_override_generic(g);

      if (value == NULL && tree_has_value(g))
         value = tree_value(g);

      if (value == NULL) {
         error_at(tree_loc(bind), "missing value for generic %pI with no "
                  "default", tree_ident(g));
         continue;
      }

      tree_t map = tree_new(T_PARAM);
      tree_set_loc(map, tree_loc(g));
      tree_set_subkind(map, P_POS);
      tree_set_pos(map, i);
      tree_set_value(map, value);

      tree_add_genmap(ctx->out, map);
   }
}

static void elab_map_generic_type(type_t generic, type_t actual, hash_t *map)
{
   assert(type_kind(generic) == T_GENERIC);

   switch (type_subkind(generic)) {
   case GTYPE_ARRAY:
      {
         type_t gelem = type_elem(generic);
         if (type_kind(gelem) == T_GENERIC && !type_has_ident(gelem))
            elab_map_generic_type(gelem, type_elem(actual), map);

         const int ndims = type_indexes(generic);
         for (int i = 0; i < ndims; i++) {
            type_t index = type_index(generic, i);
            if (type_kind(index) == T_GENERIC && !type_has_ident(index))
               elab_map_generic_type(index, index_type_of(actual, i), map);
         }
      }
      break;
   }

   hash_put(map, generic, actual);
}

static void elab_map_generic_package(tree_t generic, tree_t actual, hash_t *map)
{
   tree_t formal = tree_ref(tree_value(generic));

   const int ndecls = tree_decls(formal);
   for (int i = 0; i < ndecls; i++) {
      tree_t gd = tree_decl(formal, i);
      tree_t ad = tree_decl(actual, i);
      assert(tree_kind(gd) == tree_kind(ad));

      hash_put(map, gd, ad);

      if (is_type_decl(gd))
         hash_put(map, tree_type(gd), tree_type(ad));
   }

   const int ngenerics = tree_generics(formal);
   for (int i = 0; i < ngenerics; i++) {
      tree_t fg = tree_generic(formal, i);
      tree_t ag = tree_generic(actual, i);

      tree_t m = tree_genmap(actual, i);
      assert(tree_subkind(m) == P_POS);

      tree_t value = tree_value(m);

      switch (tree_class(fg)) {
      case C_FUNCTION:
      case C_PROCEDURE:
         // Get the actual subprogram from the generic map
         assert(tree_kind(value) == T_REF);
         hash_put(map, fg, tree_ref(value));
         break;
      case C_TYPE:
         elab_map_generic_type(tree_type(fg), tree_type(ag), map);
         break;
      case C_CONSTANT:
         if (is_literal(value)) {
            hash_put(map, fg, value);
            hash_put(map, ag, value);
         }
         else if (tree_kind(value) == T_REF) {
            tree_t ref = tree_ref(value);
            hash_put(map, fg, ref);
            hash_put(map, ag, ref);
         }
         else {
            hash_put(map, fg, ag);
         }
         break;
      case C_PACKAGE:
         elab_map_generic_package(fg, tree_ref(value), map);
         break;
      default:
         hash_put(map, fg, ag);
         break;
      }
   }

   hash_put(map, generic, actual);
}

static void elab_fold_generics(tree_t b, const elab_ctx_t *ctx)
{
   assert(tree_kind(b) == T_BLOCK);

   const int ngenerics = tree_generics(b);
   assert(tree_genmaps(b) == ngenerics);

   hash_t *map = NULL, *fixup = NULL;

   for (int i = 0; i < ngenerics; i++) {
      tree_t g = tree_generic(b, i);

      tree_t m = tree_genmap(b, i);
      assert(tree_subkind(m) == P_POS);

      tree_t value = tree_value(m);

      const class_t class = tree_class(g);
      if (fixup == NULL && class != C_CONSTANT)
         fixup = hash_new(ngenerics * 2);
      else if (map == NULL && class == C_CONSTANT)
         map = hash_new(ngenerics * 2);

      switch (class) {
      case C_CONSTANT:
         if (is_literal(value)) {
            // These values can be safely substituted for all references
            // to the generic name
            hash_put(map, g, value);
         }
         break;

      case C_TYPE:
         elab_map_generic_type(tree_type(g), tree_type(value), fixup);
         break;

      case C_PACKAGE:
         elab_map_generic_package(g, tree_ref(value), fixup);
         break;

      case C_FUNCTION:
      case C_PROCEDURE:
         hash_put(fixup, g, tree_ref(value));
         break;

      default:
         should_not_reach_here();
      }
   }

   if (fixup != NULL)
      vhdl_instance_fixup(b, fixup);

   simplify_global(b, map, ctx->jit, ctx->registry, ctx->mir);

   hash_free(map);
   hash_free(fixup);
}

static void elab_context(tree_t t)
{
   const int nctx = tree_contexts(t);
   for (int i = 0; i < nctx; i++) {
      // Make sure any referenced libraries are loaded to allow synth
      // binding to search for entities in them
      tree_t c = tree_context(t, i);
      if (tree_kind(c) == T_LIBRARY)
         lib_require(tree_ident(c));
   }
}

static void elab_inherit_context(elab_ctx_t *ctx, const elab_ctx_t *parent)
{
   ctx->parent   = parent;
   ctx->jit      = parent->jit;
   ctx->registry = parent->registry;
   ctx->mir      = parent->mir;
   ctx->roots    = parent->roots;
   ctx->nroots   = parent->nroots;
   ctx->dotted   = ctx->dotted ?: parent->dotted;
   ctx->library  = ctx->library ?: parent->library;
   ctx->out      = ctx->out ?: parent->out;
   ctx->cover    = parent->cover;
   ctx->sdf      = parent->sdf;
   ctx->inst     = ctx->inst ?: parent->inst;
   ctx->modcache = parent->modcache;
   ctx->mracache = parent->mracache;
   ctx->depth    = parent->depth + 1;
   ctx->model    = parent->model;
   ctx->errors   = error_count();
   ctx->pool     = parent->pool;
   ctx->cscope   = parent->cscope;
   ctx->hrefs    = parent->hrefs;
   ctx->binds    = parent->binds;
   ctx->packages = parent->packages;
   ctx->blockcache = parent->blockcache;
   ctx->names    = parent->names;
   ctx->paths    = parent->paths;
}

static bool elab_new_errors(const elab_ctx_t *ctx)
{
   return error_count() - ctx->errors;
}

static void elab_lower(tree_t b, elab_ctx_t *ctx)
{
   tree_t hier = tree_decl(b, 0);
   assert(tree_kind(hier) == T_HIER);

   if (tree_subkind(hier) == T_VERILOG)
      vlog_lower_block(ctx->mir, ctx->parent->cloned ?: ctx->parent->dotted, b);
   else {
      ctx->lowered = lower_instance(ctx->registry, ctx->parent->lowered,
                                    ctx->cover, ctx->cscope, b);

#ifdef DEBUG
      if (ctx->cloned != NULL) {
         // Cloned blocks must have identical layout
         mir_unit_t *new = mir_get_unit(ctx->mir, ctx->dotted);
         mir_unit_t *orig = mir_get_unit(ctx->mir, ctx->cloned);
         mir_compare_layout(new, orig);
      }
#endif
   }

   if (ctx->inst != NULL)
      diag_add_hint_fn(elab_hint_fn, ctx->inst);

   ctx->scope = create_scope(ctx->model, b, ctx->parent->scope);

   if (ctx->inst != NULL)
      diag_remove_hint_fn(elab_hint_fn, ctx->inst);
}

static bool elab_can_clone_instance(elab_instance_t *ei, const elab_ctx_t *ctx)
{
   if (ei == NULL)
      return false;
   else if (cover_is_null(ei->cscope) && cover_is_null(ctx->cscope))
      return true;

   return cover_compatible_spec(ctx->cover, ei->cscope, ctx->cscope);
}

static vlog_node_t elab_imported_name(ident_t name, vlog_node_t body)
{
   // Find a constant which is imported into this scope from a package or
   // an object in the compilation unit scope

   vlog_symtab_t *st = NULL;
   vlog_node_t result = NULL;
   bool wildcard = false, ambiguous = false;

   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) != V_IMPORT_DECL)
         continue;
      else if (vlog_has_ident(d) && vlog_ident(d) != name)
         continue;

      if (st == NULL)
         st = vlog_symtab_new();

      vlog_node_t p = vlog_symtab_query_package(st, vlog_ref(d), name);
      if (p == NULL || p == result)
         continue;
      else if ((vlog_kind(p) == V_VAR_DECL || vlog_kind(p) == V_NET_DECL)
               && vlog_kind(vlog_ref(d)) == V_NAMESPACE)
         ;   // Variable in the compilation unit scope
      else if (vlog_kind(p) != V_LOCALPARAM && vlog_kind(p) != V_ENUM_NAME)
         continue;
      else if (vlog_has_ident(d)) {
         result = p;
         wildcard = ambiguous = false;
         break;
      }

      ambiguous |= wildcard;
      wildcard = true;
      result = p;
   }

   if (st != NULL)
      vlog_symtab_free(st);

   return ambiguous ? NULL : result;
}

static bool elab_declared_before(vlog_node_t d, const loc_t *loc)
{
   const loc_t *dl = vlog_loc(d);
   if (dl->file_ref != loc->file_ref || dl->first_line < loc->first_line)
      return true;

   return dl->first_line == loc->first_line
      && dl->first_column <= loc->first_column;
}

static vlog_node_t elab_implicit_port(ident_t name, const loc_t *loc,
                                      bool has_default, const elab_ctx_t *ctx)
{
   // Find the object connected to port NAME by a .* connection.  The names
   // declared after it are not visible, see 1800-2023 section 23.3.2.4, but
   // are only ignored for a port with a default value.

   for (const elab_ctx_t *it = ctx->parent; it != NULL; it = it->parent) {
      if (it->out == NULL || tree_decls(it->out) == 0)
         break;

      tree_t hier = tree_decl(it->out, 0);
      if (tree_kind(hier) != T_HIER || !tree_has_ref(hier))
         break;

      tree_t wrap = tree_ref(hier);
      if (tree_kind(wrap) != T_VERILOG)
         break;

      vlog_node_t body = tree_vlog(wrap);

      const int ndecls = vlog_decls(body);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(body, i);
         switch (vlog_kind(d)) {
         case V_NET_DECL:
         case V_VAR_DECL:
         case V_PORT_DECL:
         case V_PARAM_DECL:
         case V_LOCALPARAM:
            if (vlog_ident(d) == name) {
               if (has_default && !elab_declared_before(d, loc)) {
                  diag_t *diag = diag_new(DIAG_WARN, loc);
                  diag_printf(diag, "port %pQ keeps its default value as %pQ "
                              "is declared after this connection", name, name);
                  diag_hint(diag, vlog_loc(d), "declared here");
                  diag_hint(diag, loc, "not visible here");
                  diag_emit(diag);
                  break;
               }

               vlog_node_t ref = vlog_new(V_REF);
               vlog_set_loc(ref, loc);
               vlog_set_ident(ref, name);
               vlog_set_ref(ref, d);
               return ref;
            }
            break;
         case V_IMPORT_DECL:
            break;
         default:
            if (vlog_has_ident(d) && vlog_ident(d) == name)
               return NULL;   // Hides objects in the enclosing scopes
            break;
         }
      }

      vlog_node_t p = elab_imported_name(name, body);
      if (p != NULL) {
         vlog_node_t ref = vlog_new(V_REF);
         vlog_set_loc(ref, loc);
         vlog_set_ident(ref, name);
         vlog_set_ref(ref, p);
         return ref;
      }

      if (!it->generate)
         break;   // Do not search outside the module
   }

   return NULL;
}

static bool elab_can_drive_from_port(vlog_node_t v)
{
   // An output port can be connected to a variable as well as to a net,
   // see 1800-2023 section 23.3.3.2

   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
      if (!vlog_has_ref(v))
         return false;
      else {
         vlog_node_t d = vlog_ref(v);
         if (vlog_kind(d) == V_PORT_DECL && vlog_has_ref(d))
            d = vlog_ref(d);

         if (vlog_kind(d) == V_VAR_DECL)
            return !(vlog_flags(d) & VLOG_F_CONST);
         else
            return vlog_is_net(d);
      }
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      return elab_can_drive_from_port(vlog_value(v));
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (!elab_can_drive_from_port(vlog_param(v, i)))
               return false;
         }

         return true;
      }
   default:
      return vlog_is_net(v);
   }
}

static vlog_node_t elab_slice_port(vlog_node_t value, vlog_node_t port,
                                   vlog_node_t inst, int nth, const loc_t *loc)
{
   // The part of a port connection for one element of an array of
   // instances where NTH is counted from the right bound of the range, see
   // 1800-2023 section 23.3.3.5

   if (vlog_kind(value) == V_NUMBER && number_is_fill(vlog_number(value)))
      return value;

   const int count = vlog_size(vlog_range(inst, 0));

   if (vlog_is_array(value)) {
      // Each instance is connected to one element unless the port is an
      // array with the same number of dimensions
      if (vlog_kind(value) != V_REF || vlog_ranges(port) > 0) {
         if (vlog_kind(value) == V_REF
             && vlog_ranges(vlog_ref(value)) == vlog_ranges(port))
            return value;

         error_at(loc, "sorry, this connection of an unpacked array to an "
                  "array of instances is not supported");
         return NULL;
      }

      vlog_node_t dim = vlog_get_dim(value, 0);

      int64_t left, right;
      if (vlog_ranges(vlog_ref(value)) != 1 || vlog_size(dim) != count
          || !vlog_bounds(dim, &left, &right)) {
         error_at(loc, "array connected to port %pQ does not have %d elements",
                  vlog_ident(port), count);
         return NULL;
      }

      vlog_node_t index = vlog_new(V_NUMBER);
      vlog_set_loc(index, loc);
      vlog_set_number(index, number_from_int(left < right ? right - nth
                                             : right + nth));

      vlog_node_t elem = vlog_new(V_BIT_SELECT);
      vlog_set_loc(elem, loc);
      vlog_set_value(elem, value);
      vlog_add_param(elem, index);
      return elem;
   }

   const unsigned pwidth = vlog_width(port), vwidth = vlog_width(value);
   if (vwidth == pwidth)
      return value;   // Connected to every instance
   else if (vwidth != pwidth * count || vlog_is_real(value)) {
      diag_t *d = diag_new(DIAG_ERROR, loc);
      diag_printf(d, "connection to port %pQ of an array of %d instances has "
                  "width %u but must have width %u or %u", vlog_ident(port),
                  count, vwidth, pwidth, pwidth * count);
      diag_hint(d, vlog_loc(port), "%pQ declared here", vlog_ident(port));
      diag_hint(d, loc, "connection to instance %pQ", vlog_ident(inst));
      diag_emit(d);
      return NULL;
   }

   vlog_node_t slice = vlog_slice(value, nth * pwidth, pwidth);
   if (slice != NULL)
      return slice;
   else if (vlog_subkind(port) != V_PORT_INPUT) {
      error_at(loc, "sorry, this expression cannot be connected to port %pQ "
               "of an array of instances", vlog_ident(port));
      return NULL;
   }

   // Any other expression can only be an input
   vlog_node_t low = vlog_new(V_NUMBER);
   vlog_set_loc(low, loc);
   vlog_set_number(low, number_from_int(nth * pwidth));

   vlog_node_t shift = vlog_new(V_BINARY);
   vlog_set_loc(shift, loc);
   vlog_set_subkind(shift, V_BINARY_SHIFT_RL);
   vlog_set_left(shift, value);
   vlog_set_right(shift, low);

   vlog_node_t width = vlog_new(V_NUMBER);
   vlog_set_loc(width, loc);
   vlog_set_number(width, number_from_int(pwidth));

   vlog_node_t cast = vlog_new(V_CAST);
   vlog_set_loc(cast, loc);
   vlog_set_subkind(cast, V_CAST_WIDTH);
   vlog_set_left(cast, width);
   vlog_set_value(cast, shift);
   return cast;
}

typedef A(tree_t) block_list_t;

typedef struct {
   const elab_ctx_t *ctx;      // Scope for names resolved early or NULL
   rt_scope_t       *scope;
   vlog_node_t       defparam;
   hset_t           *bound;    // Names from the expressions of modports
   hash_t           *subrs;    // Names of subroutines outside of calls
} elab_rewrite_t;

typedef struct {
   vlog_node_t  prefix;
   hset_t      *bound;
} modport_name_t;

static vlog_node_t elab_rewrite_hier_ref_cb(vlog_node_t v, void *arg);
static vlog_node_t elab_fold_index_cb(vlog_node_t v, void *arg);
static void elab_check_modport_target(vlog_node_t v, const elab_rewrite_t *rw);

static void elab_rewrite_pre_cb(vlog_node_t v, void *arg)
{
   // The target of a parameter override is not the value of the parameter
   elab_rewrite_t *rw = arg;
   if (vlog_kind(v) == V_DEFPARAM)
      rw->defparam = vlog_target(v);
}

static void elab_early_names(vlog_node_t v, const elab_ctx_t *ctx)
{
   // Bind the names in interfaces which are already elaborated so the types
   // and parameter values are known when this part of the module is lowered

   vlog_rewrite(v, NULL, elab_fold_index_cb, (void *)ctx);

   elab_rewrite_t rw = { .ctx = ctx };
   vlog_rewrite(v, elab_rewrite_pre_cb, elab_rewrite_hier_ref_cb, &rw);
}

static bool elab_has_interface_ports(vlog_node_t mod)
{
   if (vlog_kind(mod) != V_MODULE)
      return false;

   const int nports = vlog_ports(mod);
   for (int i = 0; i < nports; i++) {
      if (vlog_kind(vlog_ref(vlog_port(mod, i))) == V_INTERFACE_PORT)
         return true;
   }

   return false;
}

static ident_t elab_mod_ref_name(vlog_node_t v)
{
   int64_t index;
   if (vlog_params(v) == 0)
      return vlog_ident(v);
   else if (vlog_get_const(vlog_param(v, 0), &index))
      return ident_sprintf("%s[%"PRIi64"]", istr(vlog_ident(v)), index);
   else
      return NULL;
}

static void elab_named_blocks(tree_t where, ident_t id, block_list_t *out)
{
   // Find the block called ID or all the elements of an array of instances
   // with this name from left to right

   const int nstmts = tree_stmts(where);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(where, i);
      if (tree_kind(s) != T_BLOCK)
         continue;

      ident_t name = tree_ident(s);
      if (name == id || (ident_starts_with(name, id)
                         && ident_until(name, '[') == id))
         APUSH(*out, s);
   }

   if (out->count > 0)
      return;

   vlog_node_t body = vlog_block_body(where), port = NULL;
   if (body == NULL)
      return;

   int nth = -1;
   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls && port == NULL; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) == V_INTERFACE_PORT && vlog_ident(d) == id)
         port = d;   // The whole array
   }

   if (port == NULL
       && (port = vlog_find_interface_port(where, id, &nth)) == NULL)
      return;

   const int nparams = vlog_params(port);
   for (int i = 0; i < nparams; i++) {
      if (nth == -1 || nth == i) {
         tree_t b = vlog_walk_mod_refs(vlog_param(port, i),
                                       tree_container(where));
         if (b != NULL)
            APUSH(*out, b);
      }
   }
}

static void elab_find_blocks(vlog_node_t ref, const elab_ctx_t *ctx,
                             block_list_t *out)
{
   // Find the instances for a hierarchical name in the scope of CTX without
   // reporting any error

   ident_t id = elab_mod_ref_name(ref);
   if (id == NULL)
      return;

   if (vlog_has_value(ref)) {
      block_list_t prefix = AINIT;
      elab_find_blocks(vlog_value(ref), ctx, &prefix);

      if (prefix.count == 1)
         elab_named_blocks(prefix.items[0], id, out);

      ACLEAR(prefix);
      return;
   }

   for (const elab_ctx_t *it = ctx; it != NULL && out->count == 0;
        it = it->parent) {
      if (it->out != NULL)
         elab_named_blocks(it->out, id, out);
   }
}

static void elab_find_slice(vlog_node_t ref, const elab_ctx_t *ctx,
                            block_list_t *out)
{
   // Find a part of an array of instances such as "bus[4:7]"

   int64_t first, last;
   if (!vlog_get_const(vlog_param(ref, 0), &first)
       || !vlog_get_const(vlog_param(ref, 1), &last))
      return;

   vlog_node_t whole = vlog_new(V_MOD_REF);
   vlog_set_loc(whole, vlog_loc(ref));
   vlog_set_ident(whole, vlog_ident(ref));

   block_list_t all = AINIT, part = AINIT;
   elab_find_blocks(whole, ctx, &all);

   const int64_t low = MIN(first, last), high = MAX(first, last);
   for (int64_t i = low; i <= high && i - low < all.count; i++) {
      vlog_node_t num = vlog_new(V_NUMBER);
      vlog_set_loc(num, vlog_loc(ref));
      vlog_set_number(num, number_from_int(i));

      vlog_node_t mr = vlog_new(V_MOD_REF);
      vlog_set_loc(mr, vlog_loc(ref));
      vlog_set_ident(mr, vlog_ident(ref));
      vlog_add_param(mr, num);

      block_list_t one = AINIT;
      elab_find_blocks(mr, ctx, &one);
      if (one.count == 1)
         APUSH(part, one.items[0]);
      ACLEAR(one);
   }

   if (part.count == high - low + 1) {
      // In the order from left to right as it is written or, with an
      // indexed range, as in the declaration
      bool down = first > last;
      for (int i = 0; vlog_params(ref) > 2 && i < all.count; i++) {
         if (all.items[i] == part.items[0]) {
            down = false;
            break;
         }
         else if (all.items[i] == part.items[part.count - 1]) {
            down = true;
            break;
         }
      }

      for (int i = 0; i < part.count; i++)
         APUSH(*out, part.items[down ? part.count - 1 - i : i]);

      for (int i = 0; out->count > 1 && i < all.count; i++) {
         if (all.items[i] == out->items[0])
            break;
         else if (all.items[i] == out->items[out->count - 1]) {
            rule_at(vlog_loc(ref), "the range has the opposite direction to "
                    "the declaration of %pQ", vlog_ident(ref));
            break;
         }
      }
   }

   ACLEAR(all);
   ACLEAR(part);
}

static vlog_node_t elab_find_modport(vlog_node_t iface, ident_t id)
{
   const int ndecls = vlog_decls(iface);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(iface, i);
      if (vlog_kind(d) == V_MODPORT && vlog_ident(d) == id)
         return d;
   }

   return NULL;
}

static vlog_node_t elab_block_path(tree_t b, const elab_ctx_t *ctx)
{
   // Hierarchical name of a block starting from the top-level instance

   vlog_node_t result = NULL, last = NULL;
   for (rt_scope_t *s = find_scope(ctx->model, b); s != NULL; s = s->parent) {
      if (s->where == NULL || tree_kind(s->where) != T_BLOCK)
         continue;

      vlog_node_t mr = vlog_new(V_MOD_REF);
      vlog_set_ident(mr, tree_ident(s->where));
      vlog_set_loc(mr, tree_loc(s->where));

      if (last == NULL)
         result = mr;
      else
         vlog_set_value(last, mr);

      last = mr;
   }

   return result;
}

static bool elab_connect_interface(vlog_node_t port, vlog_node_t value,
                                   vlog_node_t inst, int nth,
                                   const loc_t *loc, const elab_ctx_t *ctx)
{
   // Bind the interface port PORT of a module body to the instances named by
   // the connection, see 1800-2023 section 25.5

   ident_t name = vlog_ident(port), modport = NULL;
   vlog_node_t base = value;
   bool ok = false;

   block_list_t blocks = AINIT;

   switch (vlog_kind(value)) {
   case V_MOD_REF:
      if (vlog_params(value) > 1)
         elab_find_slice(value, ctx->parent, &blocks);
      else
         elab_find_blocks(value, ctx->parent, &blocks);
      break;
   case V_HIER_REF:
      {
         // Either the name of a modport or an instance in another scope
         vlog_node_t mr = vlog_new(V_MOD_REF);
         vlog_set_loc(mr, vlog_loc(value));
         vlog_set_ident(mr, vlog_ident(value));
         vlog_set_value(mr, vlog_value(value));

         elab_find_blocks(mr, ctx->parent, &blocks);

         if (blocks.count == 0) {
            base = vlog_value(value);
            modport = vlog_ident(value);
            elab_find_blocks(base, ctx->parent, &blocks);
         }
      }
      break;
   case V_BIT_SELECT:
      if (vlog_kind(vlog_value(value)) == V_HIER_REF
          && vlog_params(value) == 1) {
         // Element of an array of interfaces in another scope
         vlog_node_t mr = vlog_new(V_MOD_REF);
         vlog_set_loc(mr, vlog_loc(value));
         vlog_set_ident(mr, vlog_ident(vlog_value(value)));
         vlog_set_value(mr, vlog_value(vlog_value(value)));
         vlog_add_param(mr, vlog_param(value, 0));

         elab_find_blocks(mr, ctx->parent, &blocks);
      }
      break;
   default:
      break;
   }

   for (int i = 0; i < blocks.count; i++) {
      vlog_node_t body = vlog_block_body(blocks.items[i]);
      if (body == NULL || !vlog_is_interface(body)) {
         blocks.count = 0;
         break;
      }
   }

   if (blocks.count == 0) {
      diag_t *d = diag_new(DIAG_ERROR, loc);
      diag_printf(d, "port %pQ must be connected to an instance of "
                  "an interface", name);
      diag_hint(d, vlog_loc(port), "%pQ declared here", name);
      diag_emit(d);
      goto out;
   }

   unsigned need = 1, first = 0;
   if (vlog_ranges(port) > 0) {
      int64_t left, right;
      if (!vlog_bounds(vlog_range(port, 0), &left, &right)) {
         error_at(vlog_loc(port), "range of interface port %pQ is not a "
                  "constant", name);
         goto out;
      }

      need = llabs(left - right) + 1;
   }

   if (blocks.count != need && vlog_ranges(inst) > 0) {
      // Each instance in the array is connected to a part of the interfaces
      const unsigned count = vlog_size(vlog_range(inst, 0));
      if (blocks.count == count * need) {
         first = (count - 1 - nth) * need;
         blocks.count = need;
      }
   }

   if (blocks.count != need) {
      diag_t *d = diag_new(DIAG_ERROR, loc);
      diag_printf(d, "port %pQ needs %d interface instance%s but the "
                  "connection has %d", name, need, need != 1 ? "s" : "",
                  blocks.count);
      diag_hint(d, vlog_loc(port), "%pQ declared here", name);
      diag_emit(d);
      goto out;
   }

   vlog_node_t body = vlog_block_body(blocks.items[first]);

   if (vlog_has_ident2(port) && vlog_ident2(port) != vlog_ident2(body)) {
      diag_t *d = diag_new(DIAG_ERROR, loc);
      diag_printf(d, "port %pQ is of interface %pQ but the connection is an "
                  "instance of %pQ", name, vlog_ident2(port),
                  vlog_ident2(body));
      diag_hint(d, vlog_loc(port), "%pQ declared here", name);
      diag_emit(d);
      goto out;
   }

   if (modport == NULL && !vlog_has_value(base)) {
      // An interface port with a modport connected to another port
      ident_t id = elab_mod_ref_name(base);
      for (const elab_ctx_t *it = ctx->parent; it != NULL; it = it->parent) {
         vlog_node_t up = it->out ? vlog_block_body(it->out) : NULL;
         if (up == NULL)
            break;

         const int ndecls = vlog_decls(up);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(up, i);
            if (vlog_kind(d) != V_INTERFACE_PORT || !vlog_has_value(d))
               continue;
            else if (vlog_ident(d) == ident_until(id, '['))
               modport = vlog_ident(vlog_value(d));
         }

         if (!it->generate)
            break;
      }
   }

   if (vlog_has_value(port)) {
      vlog_node_t ref = vlog_value(port);
      if (modport != NULL && modport != vlog_ident(ref)) {
         diag_t *d = diag_new(DIAG_ERROR, loc);
         diag_printf(d, "port %pQ has modport %pQ but the connection has "
                     "modport %pQ", name, vlog_ident(ref), modport);
         diag_hint(d, vlog_loc(port), "%pQ declared here", name);
         diag_emit(d);
         goto out;
      }

      if (elab_find_modport(body, vlog_ident(ref)) == NULL) {
         error_at(vlog_loc(ref), "interface %pQ has no modport %pQ",
                  vlog_ident2(body), vlog_ident(ref));
         goto out;
      }
   }
   else if (modport != NULL) {
      if (elab_find_modport(body, modport) == NULL) {
         error_at(loc, "interface %pQ has no modport %pQ",
                  vlog_ident2(body), modport);
         goto out;
      }

      vlog_node_t ref = vlog_new(V_MOD_REF);
      vlog_set_loc(ref, loc);
      vlog_set_ident(ref, modport);

      vlog_set_value(port, ref);
   }

   for (int i = 0; i < need; i++) {
      vlog_node_t path = elab_block_path(blocks.items[first + i], ctx);
      assert(path != NULL);
      vlog_add_param(port, path);
   }

   ok = true;

 out:
   ACLEAR(blocks);
   return ok;
}

static void elab_interface_ports(vlog_node_t mod, vlog_node_t body,
                                 vlog_node_t inst, int nth,
                                 const elab_ctx_t *ctx)
{
   ident_t star_name = ident_new("*");
   const int nports = vlog_ports(mod);
   const int nparams = inst != NULL ? vlog_params(inst) : 0;
   const int ndecls = vlog_decls(body);

   for (int i = 0; i < nports; i++) {
      vlog_node_t orig = vlog_ref(vlog_port(mod, i)), port = NULL;
      if (vlog_kind(orig) != V_INTERFACE_PORT)
         continue;

      ident_t name = vlog_ident(orig);

      for (int j = 0; j < ndecls && port == NULL; j++) {
         vlog_node_t d = vlog_decl(body, j);
         if (vlog_kind(d) == V_INTERFACE_PORT && vlog_ident(d) == name)
            port = d;
      }
      assert(port != NULL);

      vlog_node_t conn = NULL, star = NULL;
      for (int j = 0; j < nparams; j++) {
         vlog_node_t c = vlog_param(inst, j);
         if (!vlog_has_ident(c)) {
            if (j == i)
               conn = c;
         }
         else if (vlog_ident(c) == star_name)
            star = c;
         else if (vlog_ident(c) == name)
            conn = c;
      }

      if (conn != NULL && vlog_has_value(conn))
         elab_connect_interface(port, vlog_value(conn), inst, nth,
                                vlog_loc(conn), ctx);
      else if (conn == NULL && star != NULL) {
         vlog_node_t mr = vlog_new(V_MOD_REF);
         vlog_set_loc(mr, vlog_loc(star));
         vlog_set_ident(mr, name);

         elab_connect_interface(port, mr, inst, nth, vlog_loc(star), ctx);
      }
      else {
         // Unlike other ports these cannot be left open
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(inst ?: port));
         diag_printf(d, "interface port %pQ of module %pQ is not connected",
                     name, vlog_ident2(mod));
         diag_hint(d, vlog_loc(port), "%pQ declared here", name);
         diag_emit(d);
      }
   }
}

static void elab_missing_ports(vlog_node_t *ports, int count, vlog_node_t mod,
                               vlog_node_t inst, bool top)
{
   // One warning for all the ports of an instance

   diag_t *d = diag_new(DIAG_WARN, vlog_loc(inst));

   if (count == 1) {
      ident_t name = vlog_ident(ports[0]);
      diag_printf(d, "missing port connection for %pQ", name);
      diag_hint(d, vlog_loc(ports[0]), "%pQ declared here", name);
   }
   else {
      const int max = 4;
      diag_printf(d, "missing port connections for ");
      for (int i = 0; i < MIN(count, max); i++)
         diag_printf(d, "%s%pQ", i == 0 ? "" :
                     (i == count - 1 ? " and " : ", "), vlog_ident(ports[i]));

      if (count > max)
         diag_printf(d, " and %d more", count - max);
   }

   if (top)
      diag_hint(d, vlog_loc(inst), "top-level module %pQ", vlog_ident2(mod));
   else
      diag_hint(d, vlog_loc(inst), "instance %pQ", vlog_ident(inst));

   diag_emit(d);
}

static vlog_node_t elab_unconnected_port(vlog_node_t mod, vlog_node_t port)
{
   // Value given by the unconnected_drive directive, see 1800-2023 section
   // 22.9

   if (vlog_kind(mod) != V_MODULE || vlog_subkind(port) != V_PORT_INPUT)
      return NULL;

   const vlog_flags_t flags = vlog_flags(mod);
   if (!(flags & (VLOG_F_PULL0 | VLOG_F_PULL1)))
      return NULL;

   vlog_node_t v = vlog_new(V_NUMBER);
   vlog_set_loc(v, vlog_loc(port));
   vlog_set_number(v, number_new(flags & VLOG_F_PULL1 ? "'1" : "'0", NULL));
   return v;
}

static void elab_verilog_ports(vlog_node_t mod, vlog_node_t list,
                               vlog_node_t inst, int nth, elab_instance_t *ei,
                               const elab_ctx_t *ctx)
{
   assert(vlog_kind(inst) == V_MOD_INST);

   const vlog_kind_t mod_kind = vlog_kind(mod);
   const bool no_dir = (mod_kind == V_MODULE || mod_kind == V_INST_BODY)
      && (vlog_flags(mod) & VLOG_F_NO_DIR);

   const int nports = vlog_kind(mod) == V_PROGRAM ? 0 : vlog_ports(mod);
   const int nparams = vlog_params(inst);

   ident_t star_name = ident_new("*");

   // The name ".*" may be given even if it does not connect any port
   int nconns = nparams;
   for (int i = 0; i < nparams && nconns > nports; i++) {
      vlog_node_t conn = vlog_param(inst, i);
      if (vlog_has_ident(conn) && vlog_ident(conn) == star_name)
         nconns--;
   }

   if (nconns > nports) {
      error_at(vlog_loc(inst), "expected at most %d port connections for "
               "module %pQ but found %d", nports, vlog_ident2(ei->body),
               nconns);
      return;
   }

   LOCAL_BIT_MASK used;
   mask_init(&used, nparams);

   SCOPED_A(vlog_node_t) missing = AINIT;

   vlog_node_t star = NULL;
   for (int i = 0; i < nparams; i++) {
      vlog_node_t conn = vlog_param(inst, i);
      if (vlog_has_ident(conn) && vlog_ident(conn) == star_name) {
         star = conn;
         mask_set(&used, i);
      }
   }

   for (int i = 0, pos = 0; i < nports; i++) {
      vlog_node_t port = vlog_ref(vlog_port(mod, i)), conn = NULL;
      const bool is_iface = vlog_kind(port) == V_INTERFACE_PORT;
      if (!is_iface)
         port = vlog_ref(vlog_port(ei->body, pos++));

      // The name in a port expression can be different inside the module
      ident_t port_name = vlog_ident(vlog_port(mod, i));

      if (i < nparams && vlog_param(inst, i) != star) {
         conn = vlog_param(inst, i);
         assert(vlog_kind(conn) == V_PORT_CONN);

         if (vlog_has_ident(conn) && vlog_ident(conn) != port_name)
            conn = NULL;
         else
            mask_set(&used, i);
      }

      if (conn == NULL) {
         for (int j = 0; j < nparams; j++) {
            vlog_node_t cj = vlog_param(inst, j);
            if (vlog_has_ident(cj) && vlog_ident(cj) == port_name) {
               conn = cj;
               mask_set(&used, j);
               break;
            }
         }
      }

      if (is_iface)
         continue;   // See elab_interface_ports

      vlog_node_t value = NULL;
      if (conn != NULL) {
         if (vlog_has_value(conn))
            value = vlog_value(conn);
         else if (vlog_has_ident(conn) || vlog_subkind(port) != V_PORT_INPUT
                  || !vlog_has_value(port)) {
            // Only a blank position selects the default value
            if ((value = elab_unconnected_port(mod, port)) == NULL)
               continue;
         }
         else
            conn = NULL;
      }
      else if (star != NULL)
         value = elab_implicit_port(port_name, vlog_loc(star),
                                    vlog_subkind(port) == V_PORT_INPUT
                                    && vlog_has_value(port), ctx);

      if (value == NULL && vlog_subkind(port) == V_PORT_INPUT
          && vlog_has_value(port))
         value = vlog_value(port);   // Default value

      if (value == NULL && star == NULL) {
         // An empty position in the list of ports does not have a name
         if (!ident_starts_with(port_name, ident_new("null#")))
            APUSH(missing, port);

         if ((value = elab_unconnected_port(mod, port)) == NULL)
            continue;
      }

      if (value == NULL) {

         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(inst));
         diag_printf(d, "missing port connection for %pQ", port_name);
         diag_hint(d, vlog_loc(port), "%pQ declared here", port_name);
         diag_hint(d, vlog_loc(inst), "instance %pQ", vlog_ident(inst));
         diag_emit(d);
         continue;
      }

      const loc_t *loc = vlog_loc(conn ?: star ?: inst);

      vlog_node_t bound = value;
      if (conn != NULL)
         bound = vlog_bind_connection(value, port);

      if (bound == NULL)
         continue;   // Was an error in the pattern
      else if (bound != value)
         value = bound;   // Same value for all instances in an array
      else if (vlog_ranges(inst) > 0 && (conn != NULL || star != NULL)) {
         value = elab_slice_port(value, port, inst, nth, loc);
         if (value == NULL)
            continue;
      }

      v_port_kind_t kind = vlog_subkind(port);
      if (kind == V_PORT_INOUT && no_dir && !vlog_is_net(value)) {
         // Often meant as an input, see vlog_lower_port_map
         diag_t *d = rule_diag(loc);
         diag_printf(d, "inout port %pQ is treated as an input port as it is "
                     "not connected to a net", port_name);
         diag_hint(d, vlog_loc(port), "%pQ declared here", port_name);
         diag_hint(d, loc, "connection of %pQ", port_name);
         diag_emit(d);
         kind = V_PORT_INPUT;
      }

      if (kind == V_PORT_INOUT && vlog_kind(value) == V_CONCAT
          && vlog_has_value(value)) {
         // See 1800-2023 section 23.3.3.2
         diag_t *d = diag_new(DIAG_ERROR, loc);
         diag_printf(d, "a replication cannot be connected to inout port %pQ",
                     port_name);
         diag_hint(d, vlog_loc(port), "%pQ declared here", port_name);
         diag_hint(d, loc, "connection of %pQ", port_name);
         diag_emit(d);
         continue;
      }

      if (kind != V_PORT_INPUT && !vlog_is_net(value)
          && (kind != V_PORT_OUTPUT || !elab_can_drive_from_port(value))) {
         diag_t *d = diag_new(DIAG_ERROR, loc);
         if (vlog_kind(value) == V_REF)
            diag_printf(d, "%pQ", vlog_ident(value));
         else
            diag_printf(d, "expression");
         diag_printf(d, " cannot be driven by continuous assignment from "
                     "port %pQ", vlog_ident(port));
         diag_emit(d);
         continue;
      }

      if (kind != V_PORT_INPUT)
         vlog_check_enum_port(port, value, loc);

      vlog_node_t map = vlog_new(V_PORT_MAP);
      vlog_set_ident(map, port_name);
      vlog_set_ref(map, port);
      vlog_set_value(map, value);
      vlog_set_loc(map, loc);

      if (kind == V_PORT_OUTPUT && vlog_kind(mod) == V_PRIMITIVE
          && vlog_has_delay(list))
         vlog_set_delay(map, vlog_delay(list));

      if (kind != V_PORT_INPUT) {
         const elab_rewrite_t rw = { .ctx = ctx->parent };
         elab_check_modport_target(value, &rw);
      }

      if (kind == V_PORT_OUTPUT && ctx->parent->drivers != NULL)
         vlog_drivers_add_port(ctx->parent->drivers, map);

      tree_t wrap = tree_new(T_VERILOG);
      tree_set_ident(wrap, vlog_ident(port));
      tree_set_vlog(wrap, map);
      tree_set_loc(wrap, vlog_loc(port));

      tree_add_decl(ctx->out, wrap);
   }

   if (missing.count > 0)
      elab_missing_ports(missing.items, missing.count, mod, inst,
                         ctx->parent->parent == NULL);

   if (mask_popcount(&used) == nparams)
      return;

   for (int i = 0; i < nparams; i++) {
      if (!mask_test(&used, i)) {
         vlog_node_t conn = vlog_param(inst, i);
         assert(vlog_has_ident(conn));

         error_at(vlog_loc(conn), "port %pQ not found in %pQ",
                  vlog_ident(conn), vlog_ident2(ei->body));
      }
   }
}

static void elab_match_defparams(ident_t name, const elab_ctx_t *ctx,
                                 defparam_list_t *out)
{
   // Parameter overrides from enclosing scopes that refer to the
   // instance or generate block NAME or something inside it
   if (ctx->defparams == NULL)
      return;

   for (int i = 0; i < ctx->defparams->count; i++) {
      defparam_entry_t e = ctx->defparams->items[i];
      if (e.depth < e.defparam->npath
          && e.defparam->path[e.depth] == name) {
         e.depth++;
         APUSH(*out, e);
      }
   }
}

static void elab_apply_defparams(vlog_node_t mod, vlog_node_t body,
                                 const defparam_list_t *list)
{
   for (int i = 0; i < list->count; i++) {
      defparam_entry_t e = list->items[i];
      if (e.depth != e.defparam->npath)
         continue;

      vlog_node_t target = vlog_target(e.defparam->node);
      ident_t name = vlog_ident(target);

      vlog_node_t decl = NULL;
      const int ndecls = vlog_decls(mod);
      for (int j = 0; j < ndecls && decl == NULL; j++) {
         vlog_node_t d = vlog_decl(mod, j);
         if (vlog_kind(d) == V_PARAM_DECL && vlog_ident(d) == name)
            decl = d;
      }

      e.defparam->uses++;

      if (decl == NULL) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(target));
         diag_printf(d, "module %pQ has no parameter %pQ",
                     vlog_ident2(mod), name);
         diag_hint(d, vlog_loc(mod), "module %pQ declared here",
                   vlog_ident2(mod));
         diag_emit(d);
         continue;
      }

      const int nbody = vlog_decls(body);
      for (int j = 0; j < nbody; j++) {
         vlog_node_t d = vlog_decl(body, j);
         if (vlog_kind(d) == V_LOCALPARAM && vlog_ident(d) == name) {
            vlog_set_value(d, vlog_value(e.defparam->node));
            break;
         }
      }
   }
}

static void elab_own_defparams(vlog_node_t mod, vlog_node_t body)
{
   // Parameter overrides in a module for its own parameters

   if (vlog_kind(mod) != V_MODULE)
      return;

   const int nstmts = vlog_stmts(body);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(body, i);
      if (vlog_kind(s) != V_DEFPARAM)
         continue;

      vlog_node_t mr = vlog_value(vlog_target(s));
      if (vlog_has_value(mr) || vlog_params(mr) > 0
          || vlog_ident(mr) != vlog_ident2(mod))
         continue;

      elab_defparam_t dp = { .node = s };
      defparam_entry_t e = { .defparam = &dp };
      const defparam_list_t list = { .items = &e, .count = 1 };
      elab_apply_defparams(mod, body, &list);
   }
}

static vlog_node_t elab_parse_param_string(vlog_node_t param, const char *str)
{
   // Value of a parameter given on the command line: a Verilog number, a
   // real number or otherwise a string

   const loc_t *loc = vlog_loc(param);

   vlog_node_t dt = vlog_get_type(param);
   const bool is_string = dt != NULL && vlog_kind(dt) == V_DATA_TYPE
      && vlog_subkind(dt) == DT_STRING;

   char *end;
   vlog_node_t v = NULL;
   if (is_string || *str == '\0')
      ;
   else if (strchr(str, '\'') != NULL) {
      const char *p = str + strspn(str, "0123456789_");
      if (*p++ == '\'') {
         if (*p == 's' || *p == 'S')
            p++;

         const char *digits = "01xXzZ_?";
         switch (*p) {
         case 'b': case 'B': p++; break;
         case 'o': case 'O': p++; digits = "01234567xXzZ_?"; break;
         case 'd': case 'D': p++; digits = "0123456789xXzZ_?"; break;
         case 'h': case 'H':
            p++;
            digits = "0123456789abcdefABCDEFxXzZ_?";
            break;
         default:
            if (p[-1] != '\'' || p[0] == '\0' || p[1] != '\0')
               digits = "";
            break;
         }

         if (*p != '\0' && *p != '_' && p[strspn(p, digits)] == '\0') {
            v = vlog_new(V_NUMBER);
            vlog_set_number(v, number_new(str, loc));
         }
      }
   }
   else if (str[strspn(str, "+-0123456789")] == '\0') {
      errno = 0;
      const long long ival = strtoll(str, &end, 10);
      if (*end == '\0' && errno == 0) {
         v = vlog_new(V_NUMBER);
         if (ival >= INT32_MIN && ival <= INT32_MAX) {
            // The same type as a number without a size in the source
            LOCAL_TEXT_BUF tb = tb_new();
            tb_printf(tb, "32'sh%x", (unsigned)(int32_t)ival);
            vlog_set_number(v, number_new(tb_get(tb), loc));
         }
         else
            vlog_set_number(v, number_from_int(ival));
      }
   }
   else if (str[strspn(str, "+-.0123456789eE")] == '\0') {
      const double dval = strtod(str, &end);
      if (*end == '\0') {
         v = vlog_new(V_REAL);
         vlog_set_dval(v, dval);
      }
   }

   if (v == NULL) {
      if (dt != NULL && !is_string
          && !(is_implicit_data_type(dt) && vlog_ranges(dt) == 0))
         fatal("failed to parse \"%s\" as a value for parameter %pQ", str,
               vlog_ident(param));

      v = vlog_new(V_STRING);
      vlog_set_number(v, number_from_string(str, strlen(str)));
   }

   vlog_set_loc(v, loc);
   return v;
}

static bool elab_has_param_value(vlog_node_t list, ident_t name, int nth)
{
   // True if the instance assigns a value to the parameter

   const int nparams = vlog_params(list);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(list, i);
      if (vlog_has_ident(p) ? vlog_ident(p) == name : i == nth)
         return vlog_has_value(p);
   }

   return false;
}

static bool elab_override_params(vlog_node_t mod, vlog_node_t body,
                                 vlog_node_t list, ident_t label,
                                 const elab_ctx_t *ctx)
{
   // Parameter values given on the command line as for the generics of a
   // VHDL instance.  Returns true if any of these is only for this
   // instance.  May be called without a body to find this out.

   if (generic_override == NULL || vlog_kind(mod) != V_MODULE)
      return false;

   LOCAL_TEXT_BUF tb = tb_new();
   if (ctx->parent != NULL) {
      elab_override_path(ctx, false, tb);
      tb_printf(tb, "%s.", istr(label));
   }

   const size_t tblen = tb_len(tb);

   bool unique = false;
   const int ndecls = vlog_decls(mod);
   for (int i = 0, nth = 0; i < ndecls; i++) {
      vlog_node_t p = vlog_decl(mod, i);
      if (vlog_kind(p) != V_PARAM_DECL)
         continue;

      ident_t name = vlog_ident(p);

      tb_trim(tb, tblen);
      tb_istr(tb, name);
      ident_t path = ident_new(tb_get(tb));

      const bool has_value = elab_has_param_value(list, name, nth++);

      generic_list_t *it = elab_find_override(path, NULL, false);
      if (it == NULL && !has_value)
         it = elab_find_override(path, NULL, true);

      if (it == NULL)
         continue;

      if (body == NULL) {
         // The same for all instances with the pattern "*.NAME"
         const char *str = istr(it->name);
         unique |= !it->pattern || strncmp(str, "*.", 2) != 0
            || strpbrk(str + 2, "*.") != NULL;
         continue;
      }

      it->uses++;

      if (vlog_ranges(p) > 0)
         fatal("cannot override array parameter %pQ", name);

      const int nbody = vlog_decls(body);
      for (int j = 0; j < nbody; j++) {
         vlog_node_t d = vlog_decl(body, j);
         if (vlog_kind(d) == V_LOCALPARAM && vlog_ident(d) == name) {
            vlog_set_value(d, elab_parse_param_string(p, it->value));
            break;
         }
      }
   }

   return unique;
}

static void elab_special_hint_fn(diag_t *d, void *arg)
{
   vlog_node_t list = arg;
   if (!loc_invalid_p(vlog_loc(list)))
      diag_hint(d, vlog_loc(list), "while elaborating this instance of %pQ "
                "with its type parameters", vlog_ident(list));
}

static elab_special_t *elab_type_params(vlog_node_t mod, vlog_node_t list,
                                        const elab_ctx_t *ctx)
{
   // Make a copy of the module for the values of its type parameters and
   // analyse it again.  Returns NULL if this failed.

   mod_cache_t *mc = elab_cached_module(vlog_to_object(mod), ctx);
   if (mc->specials == NULL)
      mc->specials = ghash_new(4, elab_hash_inst, elab_cmp_inst);

   elab_special_t *es = ghash_get(mc->specials, list);
   if (es == NULL) {
      es = pool_calloc(ctx->pool, sizeof(elab_special_t));
      es->list = list;

      const int base_errors = error_count();

      diag_add_hint_fn(elab_special_hint_fn, list);

      vlog_node_t copy = vlog_specialise(mod, &(es->list));

      if (error_count() == base_errors)
         vlog_check(copy);

      if (error_count() == base_errors) {
         vlog_simp(copy);
         vlog_fold(copy, ctx->mir, ctx->jit);
      }

      diag_remove_hint_fn(elab_special_hint_fn, list);

      if (error_count() == base_errors)
         es->module = copy;

      ghash_put(mc->specials, list, es);
   }

   return es->module != NULL ? es : NULL;
}

static vlog_node_t elab_find_nested(ident_t modname, const elab_ctx_t *ctx)
{
   // Find a module declared inside one of the enclosing modules

   for (const elab_ctx_t *it = ctx; it != NULL; it = it->parent) {
      vlog_node_t body = it->out != NULL ? vlog_block_body(it->out) : NULL;
      if (body == NULL)
         break;

      const int nstmts = vlog_stmts(body);
      for (int i = 0; i < nstmts; i++) {
         vlog_node_t s = vlog_stmt(body, i);
         if (vlog_kind(s) == V_NESTED && vlog_ident(s) == modname)
            return vlog_ref(s);
      }

      if (!it->generate && !it->nested)
         break;   // Do not search outside the module
   }

   return NULL;
}

static object_t *elab_find_verilog_module(ident_t modname,
                                          const elab_ctx_t *ctx)
{
   vlog_node_t nested = elab_find_nested(modname, ctx);
   if (nested != NULL)
      return vlog_to_object(nested);

   ident_t qual = lib_vlog_name(ctx->library, modname);

   object_t *obj = lib_get_generic(ctx->library, qual, NULL);
   if (obj == NULL) {
      // Look in the other libraries on the command line as well
      find_module_params_t params = { .name = modname };
      lib_for_all(elab_find_module_cb, &params);
      obj = params.result;
   }

   return obj;
}

typedef struct _elab_local {
   vlog_node_t  body;     // Contains the instances
   vlog_node_t *models;   // Contents of each interface with its parameters
   unsigned     count;
   vlog_node_t  defparam; // Target of the last parameter override
   const elab_ctx_t *ctx;
   bool         ports;    // Use the instances connected to interface ports
   struct _elab_local *subs;   // Interfaces in other interfaces
   struct _elab_local *next;
} elab_local_t;

static vlog_node_t elab_interface_types(vlog_node_t mod, vlog_node_t list,
                                        vlog_node_t inst, int nth,
                                        ident_t label, const elab_ctx_t *ctx,
                                        const elab_ctx_t *new_ctx);

static vlog_node_t elab_local_names_cb(vlog_node_t v, void *arg);
static vlog_node_t elab_find_enum_name(vlog_node_t body, ident_t id);
static elab_defparam_t *elab_new_defparam(vlog_node_t v,
                                          const elab_ctx_t *ctx);

static void elab_local_defparams(elab_local_t *local, ident_t label,
                                 defparam_list_t *out)
{
   if (label == NULL)
      return;

   elab_match_defparams(label, local->ctx, out);

   const int nstmts = vlog_stmts(local->body);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(local->body, i);
      if (vlog_kind(s) != V_DEFPARAM)
         continue;

      elab_defparam_t *dp = elab_new_defparam(s, local->ctx);
      if (dp != NULL && dp->npath == 1 && dp->path[0] == label) {
         const defparam_entry_t e = { dp, 1 };
         APUSH(*out, e);
      }
   }
}

static void elab_local_pre_cb(vlog_node_t v, void *arg)
{
   elab_local_t *local = arg;
   if (vlog_kind(v) == V_DEFPARAM)
      local->defparam = vlog_target(v);
}

static vlog_node_t elab_local_interface(elab_local_t *local, vlog_node_t prefix)
{
   ident_t name = vlog_ident(prefix);

   // Find the contents of an interface which is instantiated in the same
   // module or generate block but is not elaborated yet

   const int nstmts = vlog_stmts(local->body);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t list = vlog_stmt(local->body, i);
      if (vlog_kind(list) != V_INST_LIST)
         continue;

      bool found = false;
      const int ninsts = vlog_stmts(list);
      for (int j = 0; j < ninsts && !found; j++)
         found = vlog_ident(vlog_stmt(list, j)) == name;

      if (!found)
         continue;

      if (local->models == NULL)
         local->models = xcalloc_array(nstmts, sizeof(vlog_node_t));

      if (local->models[i] == list)
         return NULL;   // Depends on its own parameters

      defparam_list_t defparams = AINIT;
      elab_local_defparams(local, elab_mod_ref_name(prefix), &defparams);

      if (defparams.count == 0 && local->models[i] != NULL)
         return local->models[i];

      vlog_node_t shared = local->models[i];

      object_t *obj = elab_find_verilog_module(vlog_ident(list), local->ctx);
      vlog_node_t mod = obj != NULL ? vlog_from_object(obj) : NULL;
      if (mod == NULL || !vlog_is_interface(mod)) {
         ACLEAR(defparams);
         return NULL;
      }

      const int nparams = vlog_params(list);
      for (int j = 0; j < nparams; j++) {
         vlog_node_t p = vlog_param(list, j);
         if (vlog_has_value(p) && is_dependent_type(vlog_value(p))) {
            ACLEAR(defparams);
            return NULL;   // See elab_interface_types
         }
      }

      local->models[i] = list;

      for (int j = 0; j < nparams; j++)
         vlog_rewrite(vlog_param(list, j), NULL, elab_local_names_cb, local);

      if (vlog_has_type_params(mod)) {
         vlog_node_t full =
            elab_interface_types(mod, list, NULL, 0, elab_mod_ref_name(prefix),
                                 local->ctx, NULL);
         const elab_special_t *es = full != NULL
            ? elab_type_params(mod, full, local->ctx) : NULL;
         if (es == NULL) {
            ACLEAR(defparams);
            return NULL;
         }

         mod = es->module;
         list = es->list;
      }

      ident_t id = ident_uniq("%s#model", istr(vlog_ident(mod)));
      vlog_node_t model = vlog_new_instance(mod, list, id);

      if (defparams.count > 0)
         elab_apply_defparams(mod, model, &defparams);

      elab_override_params(mod, model, list, elab_mod_ref_name(prefix),
                           local->ctx);

      vlog_fold(model, local->ctx->mir, local->ctx->jit);

      local->models[i] = defparams.count > 0 ? shared : model;
      local->count++;

      ACLEAR(defparams);
      return model;
   }

   return NULL;
}

static void elab_free_local(elab_local_t *local)
{
   for (elab_local_t *it = local->subs, *tmp; it != NULL; it = tmp) {
      tmp = it->next;
      elab_free_local(it);
      free(it);
   }

   free(local->models);
}

static vlog_node_t elab_interface_body(elab_local_t *local, vlog_node_t ref,
                                       tree_t *block)
{
   // Find the contents of the interface with this name as seen from a module
   // which is not elaborated yet.  Also returns the block if the interface
   // is elaborated.

   *block = NULL;

   if (!vlog_has_value(ref)) {
      int nth;
      ident_t id = elab_mod_ref_name(ref);
      vlog_node_t port = NULL;
      if (local->ports && id != NULL)
         port = vlog_body_interface_port(local->body, id, &nth);

      if (port == NULL)
         return elab_local_interface(local, ref);
      else if (nth < vlog_params(port))
         *block = vlog_walk_mod_refs(vlog_param(port, nth),
                                     tree_container(local->ctx->out));

      return *block != NULL ? vlog_block_body(*block) : NULL;
   }

   tree_t outer;
   vlog_node_t body = elab_interface_body(local, vlog_value(ref), &outer);
   if (body == NULL)
      return NULL;
   else if (outer != NULL) {
      ident_t id = elab_mod_ref_name(ref);
      if (id == NULL)
         return NULL;

      block_list_t blocks = AINIT;
      elab_named_blocks(outer, id, &blocks);

      if (blocks.count == 1)
         *block = blocks.items[0];

      ACLEAR(blocks);

      return *block != NULL ? vlog_block_body(*block) : NULL;
   }

   elab_local_t *sub = local->subs;
   for (; sub != NULL && sub->body != body; sub = sub->next)
      ;

   if (sub == NULL) {
      sub = xcalloc(sizeof(elab_local_t));
      sub->body = body;
      sub->ctx  = local->ctx;
      sub->next = local->subs;

      local->subs = sub;
   }

   return elab_local_interface(sub, ref);
}

static void elab_gen_block_name_cb(vlog_node_t v, void *arg)
{
   // The size of an object in a generate block of the same module can be
   // used in a declaration

   elab_local_t *local = arg;

   if (vlog_is_virtual_ref(v))
      return;

   vlog_node_t prefix = vlog_value(v);
   if (vlog_has_ref(v) || vlog_has_value(prefix) || vlog_params(prefix) > 0)
      return;

   const int nstmts = vlog_stmts(local->body);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(local->body, i);
      if (vlog_kind(s) != V_GEN_BLOCK || vlog_ident(s) != vlog_ident(prefix))
         continue;

      const int ndecls = vlog_decls(s);
      for (int j = 0; j < ndecls; j++) {
         vlog_node_t d = vlog_decl(s, j);
         const vlog_kind_t kind = vlog_kind(d);
         if ((kind == V_NET_DECL || kind == V_VAR_DECL)
             && vlog_ident(d) == vlog_ident(v)) {
            vlog_set_ref(v, d);
            local->count++;
         }
      }
   }
}

static vlog_node_t elab_local_names_cb(vlog_node_t v, void *arg)
{
   elab_local_t *local = arg;

   switch (vlog_kind(v)) {
   case V_DIMENSION:
   case V_LOCALPARAM:
      vlog_visit_only(v, elab_gen_block_name_cb, local, V_HIER_REF);
      return v;
   case V_HIER_REF:
      if (v == local->defparam || vlog_is_virtual_ref(v))
         return v;
      break;
   default:
      return v;
   }

   tree_t block;
   vlog_node_t model = elab_interface_body(local, vlog_value(v), &block);
   if (model == NULL || !vlog_is_interface(model))
      return v;

   vlog_node_t name = elab_find_enum_name(model, vlog_ident(v));
   if (name != NULL) {
      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_loc(ref, vlog_loc(v));
      vlog_set_ident(ref, vlog_ident(v));
      vlog_set_ref(ref, name);
      return ref;
   }

   const int ndecls = vlog_decls(model);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(model, i);
      switch (vlog_kind(d)) {
      case V_LOCALPARAM:
         if (vlog_ident(d) == vlog_ident(v)) {
            vlog_node_t ref = vlog_new(V_REF);
            vlog_set_loc(ref, vlog_loc(v));
            vlog_set_ident(ref, vlog_ident(v));
            vlog_set_ref(ref, d);
            return ref;
         }
         break;
      case V_NET_DECL:
      case V_VAR_DECL:
         // Replaced by the object in the instance later
         if (vlog_ident(d) == vlog_ident(v)) {
            vlog_set_ref(v, d);
            return v;
         }
         break;
      default:
         break;
      }
   }

   return v;
}

static void elab_unknown_name_cb(vlog_node_t v, void *arg)
{
   if (vlog_kind(v) == V_HIER_REF)
      error_at(vlog_loc(v), "the value of %pQ is not known when this "
               "declaration is elaborated", vlog_ident(v));
}

static void elab_unknown_range_cb(vlog_node_t v, void *arg)
{
   if (vlog_kind(v) == V_DIMENSION)
      vlog_visit(v, elab_unknown_name_cb, NULL);
}

static void elab_local_names(vlog_node_t body, const elab_ctx_t *ctx)
{
   // The size of a declaration can depend on the parameters of an interface
   // instantiated in the same scope.  These are calculated from the
   // parameters of the instance as this is only elaborated later.

   elab_local_t local = { .body = body, .ctx = ctx };
   vlog_rewrite(body, elab_local_pre_cb, elab_local_names_cb, &local);

   if (local.count > 0)
      vlog_fold(body, ctx->mir, ctx->jit);

   elab_free_local(&local);

   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      switch (vlog_kind(d)) {
      case V_NET_DECL:
      case V_VAR_DECL:
         vlog_visit(vlog_type(d), elab_unknown_range_cb, NULL);
         const int nranges = vlog_ranges(d);
         for (int j = 0; j < nranges; j++)
            vlog_visit(vlog_range(d, j), elab_unknown_name_cb, NULL);
         break;
      case V_LOCALPARAM:
         vlog_visit(d, elab_unknown_name_cb, NULL);
         break;
      default:
         break;
      }
   }

   const int nstmts = vlog_stmts(body);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(body, i);
      if (vlog_kind(s) != V_INST_LIST)
         continue;

      const int nparams = vlog_params(s);
      for (int j = 0; j < nparams; j++)
         vlog_visit(vlog_param(s, j), elab_unknown_name_cb, NULL);
   }
}

static void elab_unknown_member_cb(vlog_node_t v, void *arg)
{
   bool *found = arg;
   *found |= vlog_kind(v) == V_MEMBER_REF && !vlog_has_ref(v);
}

static vlog_node_t elab_declarations(vlog_node_t mod)
{
   // Copy of a module with only the parts that can have an effect on the
   // parameters of the interfaces in it.  The others may use types which
   // are not known yet.

   vlog_node_t v = vlog_new(V_MODULE);
   vlog_set_loc(v, vlog_loc(mod));
   vlog_set_ident(v, vlog_ident(mod));
   vlog_set_ident2(v, vlog_ident2(mod));
   vlog_set_ival(v, vlog_ival(mod));
   vlog_set_flags(v, vlog_flags(mod));

   const int nports = vlog_ports(mod);
   for (int i = 0; i < nports; i++)
      vlog_add_port(v, vlog_port(mod, i));

   const int ndecls = vlog_decls(mod);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(mod, i);
      const vlog_kind_t kind = vlog_kind(d);
      if (kind == V_CLASS_DECL)
         continue;
      else if (kind != V_PARAM_DECL && kind != V_TYPE_DECL) {
         bool unknown = false;
         vlog_visit(d, elab_unknown_member_cb, &unknown);
         if (unknown)
            continue;
      }

      vlog_add_decl(v, d);
   }

   const int nstmts = vlog_stmts(mod);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(mod, i);
      if (vlog_kind(s) == V_INST_LIST || vlog_kind(s) == V_DEFPARAM)
         vlog_add_stmt(v, s);
   }

   return v;
}

static vlog_node_t elab_find_interface_type(elab_local_t *local,
                                            vlog_node_t path)
{
   tree_t block;
   vlog_node_t body = elab_interface_body(local, vlog_value(path), &block);
   if (body == NULL || !vlog_is_interface(body)) {
      error_at(vlog_loc(path), "cannot find the interface with type %pQ",
               vlog_ident(path));
      return NULL;
   }

   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) == V_TYPE_DECL && vlog_ident(d) == vlog_ident(path))
         return d;
   }

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(path));
   diag_printf(d, "interface %pQ has no type named %pQ", vlog_ident2(body),
               vlog_ident(path));
   diag_hint(d, vlog_loc(body), "interface declared here");
   diag_emit(d);
   return NULL;
}

static vlog_node_t elab_interface_types(vlog_node_t mod, vlog_node_t list,
                                        vlog_node_t inst, int nth,
                                        ident_t label, const elab_ctx_t *ctx,
                                        const elab_ctx_t *new_ctx)
{
   // Find the types which a module takes from its interfaces, see 1800-2023
   // section 6.18.  Returns the list of instances with these added to the
   // values of the parameters or NULL if there was an error.

   int ntypes = 0;
   const int ndecls = vlog_decls(mod);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(mod, i);
      if (!vlog_is_interface_type(d))
         continue;

      const int nparams = vlog_params(list);
      for (int j = 0; j < nparams; j++) {
         vlog_node_t p = vlog_param(list, j);
         if (vlog_has_ident(p) && vlog_ident(p) == vlog_ident(d)) {
            error_at(vlog_loc(p), "module %s has no parameter %pQ",
                     istr(vlog_ident2(mod)), vlog_ident(p));
            return NULL;
         }
      }

      ntypes++;
   }

   if (ntypes == 0)
      return list;

   defparam_list_t defparams = AINIT;
   elab_match_defparams(label, ctx, &defparams);

   const bool has_ports = elab_has_interface_ports(mod);
   const bool shared = defparams.count == 0 && !has_ports
      && !elab_override_params(mod, NULL, list, label, ctx);

   mod_cache_t *mc = elab_cached_module(vlog_to_object(mod), ctx);
   if (mc->types == NULL)
      mc->types = ghash_new(4, elab_hash_inst, elab_cmp_inst);

   vlog_node_t full = shared ? ghash_get(mc->types, list) : NULL;
   if (full != NULL) {
      ACLEAR(defparams);
      return full;
   }

   const int base_errors = error_count();

   vlog_node_t rest = list;
   vlog_node_t part = elab_declarations(vlog_specialise(mod, &rest));

   ident_t id = ident_uniq("%s#types", istr(vlog_ident(mod)));
   vlog_node_t body = vlog_new_instance(part, rest, id);

   elab_own_defparams(part, body);

   if (defparams.count > 0)
      elab_apply_defparams(part, body, &defparams);

   elab_override_params(part, body, rest, label, ctx);

   ACLEAR(defparams);

   if (error_count() == base_errors)
      vlog_fold(body, ctx->mir, ctx->jit);

   if (error_count() == base_errors && has_ports && new_ctx != NULL)
      elab_interface_ports(part, body, inst, nth, new_ctx);

   full = vlog_new(V_INST_LIST);
   vlog_set_loc(full, vlog_loc(list));
   vlog_set_ident(full, vlog_ident(list));

   const int nstmts = vlog_stmts(list);
   for (int i = 0; i < nstmts; i++)
      vlog_add_stmt(full, vlog_stmt(list, i));

   const int nparams = vlog_params(list);
   for (int i = 0; i < nparams; i++)
      vlog_add_param(full, vlog_param(list, i));

   elab_local_t local = { .body = body, .ctx = ctx, .ports = true };

   const int nbody = vlog_decls(body);
   for (int i = 0; i < nbody && error_count() == base_errors; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (!vlog_is_interface_type(d))
         continue;

      // The parameters of the next interface can depend on the other types
      vlog_rewrite(body, elab_local_pre_cb, elab_local_names_cb, &local);

      if (error_count() == base_errors)
         vlog_fold(body, ctx->mir, ctx->jit);

      if (error_count() > base_errors)
         break;

      vlog_rewrite(d, NULL, elab_fold_index_cb, (void *)ctx);

      vlog_node_t type = elab_find_interface_type(&local, vlog_value(d));
      if (type == NULL)
         break;
      else if (is_dependent_type(type)) {
         error_at(vlog_loc(d), "type %pQ depends on itself", vlog_ident(d));
         break;
      }

      vlog_set_type(d, type);
      vlog_clear_flags(d, VLOG_F_TYPE_PARAM);

      vlog_node_t p = vlog_new(V_PARAM_ASSIGN);
      vlog_set_loc(p, vlog_loc(d));
      vlog_set_ident(p, vlog_ident(d));
      vlog_set_value(p, type);

      vlog_add_param(full, p);
   }

   elab_free_local(&local);

   if (error_count() > base_errors)
      return NULL;

   if (shared)
      ghash_put(mc->types, list, full);

   return full;
}

static void elab_add_bind(vlog_node_t v, vlog_node_t unit,
                          const elab_ctx_t *ctx)
{
   vlog_node_t target = vlog_value(v);
   ident_t name = vlog_ident(target);

   for (int i = 0; i < ctx->binds->list.count; i++) {
      // The library has two copies if the file was analysed with different
      // names
      elab_bind_t *eb = ctx->binds->list.items[i];
      if (eb->unit != unit && vlog_ident(eb->node) == vlog_ident(v)
          && vlog_kind(unit) == V_NAMESPACE
          && vlog_kind(eb->unit) == V_NAMESPACE)
         return;
   }

   elab_bind_t *eb = pool_calloc(ctx->pool, sizeof(elab_bind_t));
   eb->node   = v;
   eb->unit   = unit;
   eb->active = vlog_kind(unit) == V_NAMESPACE;

   // The name of a module hides that of an instance, see 1800-2023 section
   // 23.11
   if (strpbrk(istr(name), ".[") == NULL) {
      object_t *obj = elab_find_verilog_module(name, ctx);
      vlog_node_t mod = obj != NULL ? vlog_from_object(obj) : NULL;
      if (mod != NULL && vlog_kind(mod) == V_MODULE && vlog_ident2(mod) == name)
         eb->module = name;
   }

   const int nparams = vlog_params(v);
   if (eb->module == NULL && (nparams > 0 || eb->active)
       && strpbrk(istr(name), ".[") == NULL) {
      error_at(vlog_loc(target), "module %pQ not found in library %pI",
               name, lib_name(ctx->library));
      return;
   }

   eb->npaths = eb->module != NULL ? nparams : 1;
   eb->paths  = pool_calloc(ctx->pool, (eb->npaths + 1) * sizeof(vlog_node_t));
   eb->found  = pool_calloc(ctx->pool, (eb->npaths + 1) * sizeof(bool));

   if (eb->module == NULL)
      eb->paths[0] = target;
   else {
      for (int i = 0; i < nparams; i++)
         eb->paths[i] = vlog_param(v, i);
   }

   APUSH(ctx->binds->list, eb);
}

static void elab_find_binds(vlog_node_t mod, const elab_ctx_t *ctx);

static void elab_find_module_binds(ident_t name, const elab_ctx_t *ctx)
{
   object_t *obj = elab_find_verilog_module(name, ctx);
   vlog_node_t mod = obj != NULL ? vlog_from_object(obj) : NULL;
   if (mod != NULL && vlog_kind(mod) == V_MODULE)
      elab_find_binds(mod, ctx);
}

static void elab_find_stmt_binds(vlog_node_t v, vlog_node_t mod,
                                 const elab_ctx_t *ctx)
{
   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(v, i);
      switch (vlog_kind(s)) {
      case V_BIND:
         elab_add_bind(s, mod, ctx);
         elab_find_module_binds(vlog_ident2(s), ctx);
         break;
      case V_INST_LIST:
         elab_find_module_binds(vlog_ident(s), ctx);
         break;
      case V_NESTED:
         elab_find_binds(vlog_ref(s), ctx);
         break;
      case V_GEN_BLOCK:
      case V_FOR_GENERATE:
         elab_find_stmt_binds(s, mod, ctx);
         break;
      case V_IF_GENERATE:
         {
            const int nconds = vlog_conds(s);
            for (int j = 0; j < nconds; j++)
               elab_find_stmt_binds(vlog_cond(s, j), mod, ctx);
         }
         break;
      default:
         break;
      }
   }
}

static void elab_find_binds(vlog_node_t mod, const elab_ctx_t *ctx)
{
   // A bind directive in a module can have its target in a part of the
   // design which is elaborated earlier so find these first

   if (hash_get(ctx->binds->visited, mod) != NULL)
      return;

   hash_put(ctx->binds->visited, mod, mod);

   elab_find_stmt_binds(mod, mod, ctx);
}

static void elab_find_binds_cb(lib_t lib, ident_t name, int kind, void *arg)
{
   const elab_ctx_t *ctx = arg;

   if (strstr(istr(name), "$BIND$") == NULL)
      return;

   vlog_node_t unit = vlog_from_object(lib_get_generic(lib, name, NULL));
   if (unit == NULL || vlog_kind(unit) != V_NAMESPACE)
      return;

   const int ndecls = vlog_decls(unit);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(unit, i);
      if (vlog_kind(d) == V_BIND) {
         elab_add_bind(d, unit, ctx);
         elab_find_module_binds(vlog_ident2(d), ctx);
      }
   }
}

static bool elab_find_library_binds(lib_t lib, void *arg)
{
   lib_walk_index(lib, elab_find_binds_cb, arg);
   return true;
}

static bool elab_match_bind_path(const elab_bind_t *eb, vlog_node_t path,
                                 const elab_ctx_t *ctx)
{
   // The name of a target instance starts with a top-level module or with
   // something in the module that contains the directive

   const char *full = istr(ctx->dotted);
   const char *name = istr(vlog_ident(path));

   const char *hier = strchr(full, '.');
   if (hier == NULL)
      return false;
   else if (strcmp(hier + 1, name) == 0)
      return true;
   else if (vlog_kind(eb->unit) == V_NAMESPACE)
      return false;

   const size_t flen = strlen(full), nlen = strlen(name);
   if (nlen + 1 >= flen || full[flen - nlen - 1] != '.'
       || strcmp(full + flen - nlen, name) != 0)
      return false;

   for (const elab_ctx_t *it = ctx->parent; it != NULL; it = it->parent) {
      if (ident_len(it->dotted) == flen - nlen - 1 && it->module != NULL)
         return it->module == eb->unit;
   }

   return false;
}

static bool elab_match_bind(elab_bind_t *eb, vlog_node_t mod,
                            const elab_ctx_t *ctx)
{
   if (eb->module != NULL && eb->npaths == 0)
      return vlog_ident2(mod) == eb->module;

   for (int i = 0; i < eb->npaths; i++) {
      if (!elab_match_bind_path(eb, eb->paths[i], ctx))
         continue;

      eb->found[i] = true;

      if (eb->module == NULL || vlog_ident2(mod) == eb->module)
         return true;

      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(eb->paths[i]));
      diag_printf(d, "%pQ is an instance of module %pQ and not %pQ",
                  vlog_ident(eb->paths[i]), vlog_ident2(mod), eb->module);
      diag_emit(d);
   }

   return false;
}

static vlog_node_t elab_bound_module(vlog_node_t mod, const elab_ctx_t *ctx)
{
   // Return a copy of the module with the instances from the bind directives
   // for this instance or the original if there are none.  Returns NULL if
   // there was an error.

   if (vlog_kind(mod) != V_MODULE)
      return mod;

   elab_find_binds(mod, ctx);

   bind_list_t match = AINIT;
   for (int i = 0; i < ctx->binds->list.count; i++) {
      elab_bind_t *eb = ctx->binds->list.items[i];
      if (eb->unit == mod)
         eb->active = true;

      if (elab_match_bind(eb, mod, ctx)) {
         eb->uses++;
         APUSH(match, eb);
      }
   }

   if (match.count == 0)
      return mod;

   const size_t size = match.count * sizeof(elab_bind_t *);

   mod_cache_t *mc = elab_cached_module(vlog_to_object(mod), ctx);
   bound_module_t *bm;
   for (bm = mc->bound; bm != NULL; bm = bm->next) {
      if (bm->count == match.count && memcmp(bm->binds, match.items, size) == 0)
         break;
   }

   if (bm == NULL) {
      bm = pool_calloc(ctx->pool, sizeof(bound_module_t));
      bm->count = match.count;
      bm->binds = pool_calloc(ctx->pool, size);
      bm->next  = mc->bound;
      memcpy(bm->binds, match.items, size);

      mc->bound = bm;

      const int base_errors = error_count();
      const int nstmts = vlog_stmts(mod);

      vlog_node_t copy = vlog_copy(mod, NULL, NULL);

      for (int i = 0; i < match.count; i++)
         vlog_apply_bind(copy, match.items[i]->node);

      if (!vlog_has_type_params(copy)) {
         // Otherwise checked when the types are known
         const int new_nstmts = vlog_stmts(copy);
         for (int i = nstmts; i < new_nstmts; i++) {
            if (error_count() == base_errors)
               vlog_check(vlog_stmt(copy, i));

            if (error_count() == base_errors)
               vlog_simp(vlog_stmt(copy, i));
         }
      }

      if (error_count() == base_errors)
         bm->module = copy;
   }

   ACLEAR(match);
   return bm->module;
}

static void elab_collect_paths_cb(vlog_node_t v, void *arg)
{
   // Remember each pair of names as it is not known yet which of these are
   // blocks and variables

   elab_ctx_t *ctx = arg;

   if (vlog_is_virtual_ref(v))
      return;

   for (; vlog_has_value(v); v = vlog_value(v)) {
      vlog_node_t prefix = vlog_value(v);
      hset_insert(ctx->paths,
                  ident_prefix(vlog_ident(prefix), vlog_ident(v), '.'));
   }
}

typedef struct {
   hset_t      *paths;
   node_list_t  decls;
} elab_static_t;

static void elab_find_static_cb(vlog_node_t v, void *arg)
{
   elab_static_t *es = arg;

   switch (vlog_kind(v)) {
   case V_SEQ_BLOCK:
   case V_FORK:
   case V_TASK_DECL:
   case V_FUNC_DECL:
      break;
   default:
      return;
   }

   if (!vlog_has_ident(v))
      return;

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (vlog_kind(d) == V_LOCAL_DECL && !vlog_has_value(d)
          && !(vlog_flags(d) & VLOG_F_AUTOMATIC)
          && hset_contains(es->paths,
                           ident_prefix(vlog_ident(v), vlog_ident(d), '.')))
         APUSH(es->decls, d);
   }
}

static void elab_move_static(vlog_node_t scope, elab_static_t *es)
{
   ARESIZE(es->decls, 0);
   vlog_visit(scope, elab_find_static_cb, es);

   for (int i = 0; i < es->decls.count; i++) {
      vlog_node_t d = es->decls.items[i];
      const loc_t *loc = vlog_loc(d);

      ident_t name, base =
         ident_sprintf("%s#%d#%d", istr(vlog_ident(d)), loc->first_line,
                       loc->first_column);

      bool used = true;
      for (int nth = 1; used; nth++) {
         name = nth == 1 ? base : ident_sprintf("%s#%d", istr(base), nth);

         used = false;
         const int ndecls = vlog_decls(scope);
         for (int j = 0; j < ndecls && !used; j++)
            used = vlog_ident(vlog_decl(scope, j)) == name;
      }

      vlog_change_kind(d, V_VAR_DECL);
      vlog_set_ident(d, name);
      vlog_add_decl(scope, d);
   }
}

static void elab_gen_block_cb(vlog_node_t v, void *arg)
{
   node_list_t *list = arg;
   APUSH(*list, v);
}

static vlog_node_t elab_static_locals(vlog_node_t mod, const elab_ctx_t *ctx)
{
   // The static variables in blocks and subroutines which are referenced
   // by a hierarchical name must be stored in the module or the generate
   // block.  Returns a copy of the module with these changes or the
   // original if there are none.

   if (vlog_kind(mod) != V_MODULE || vlog_is_interface(mod))
      return mod;

   mod_cache_t *mc = elab_cached_module(vlog_to_object(mod), ctx);

   if (!mc->visited) {
      mc->visited = true;
      if (vlog_global_flags(mod) & VLOG_GF_HIER_REF)
         vlog_visit_only(mod, elab_collect_paths_cb, (void *)ctx, V_HIER_REF);
   }

   elab_static_t es = { .paths = ctx->paths };
   vlog_visit(mod, elab_find_static_cb, &es);

   if (es.decls.count == 0)
      return mod;
   else if (es.decls.count != mc->nstatic) {
      mc->nstatic = es.decls.count;
      mc->static_copy = vlog_copy(mod, NULL, NULL);

      // The inner blocks are first in the list
      node_list_t blocks = AINIT;
      vlog_visit_only(mc->static_copy, elab_gen_block_cb, &blocks,
                      V_GEN_BLOCK);

      for (int i = 0; i < blocks.count; i++)
         elab_move_static(blocks.items[i], &es);

      elab_move_static(mc->static_copy, &es);

      ACLEAR(blocks);
   }

   ACLEAR(es.decls);
   return mc->static_copy;
}

static bool elab_is_root_path(vlog_node_t path, const elab_ctx_t *ctx)
{
   const char *name = istr(vlog_ident(path));
   const size_t len = strcspn(name, ".[");

   for (int i = 0; i < ctx->nroots; i++) {
      vlog_node_t root = vlog_from_object(ctx->roots[i]);
      if (root == NULL)
         continue;

      ident_t id = vlog_ident2(root);
      if (ident_len(id) == len && strncmp(istr(id), name, len) == 0)
         return true;
   }

   return false;
}

static void elab_check_binds(const elab_ctx_t *ctx)
{
   for (int i = 0; i < ctx->binds->list.count; i++) {
      const elab_bind_t *eb = ctx->binds->list.items[i];
      if (!eb->active) {
         if (eb->uses > 0)
            error_at(vlog_loc(eb->node), "sorry, a bind directive in a module "
                     "which is only instantiated in an unused generate block "
                     "is not supported");
         continue;
      }

      for (int j = 0; j < eb->npaths; j++) {
         vlog_node_t p = eb->paths[j];
         if (eb->found[j])
            continue;
         else if (vlog_kind(eb->unit) != V_NAMESPACE
                  || elab_is_root_path(p, ctx))
            error_at(vlog_loc(p), "target instance %pQ of bind directive "
                     "not found", vlog_ident(p));
      }
   }
}

static void elab_verilog_packages(vlog_node_t v, const elab_ctx_t *ctx);

static ident_t elab_package_name(vlog_node_t pack, const elab_ctx_t *ctx)
{
   // Name of the block that contains the variables

   ident_t name;
   if (vlog_kind(pack) == V_PACKAGE)
      name = vlog_ident2(pack);
   else {
      // Compilation unit scope: use the name of the file and the position
      // of these declarations in it if there are several groups
      const char *file = loc_file_str(vlog_loc(pack)) ?: "";
      for (const char *p = file; *p != '\0'; p++) {
         if (*p == '/' || *p == '\\')
            file = p + 1;
      }

      LOCAL_TEXT_BUF tb = tb_new();
      for (const char *p = file; *p != '\0' && *p != '.'; p++)
         tb_append(tb, isalnum_iso88591(*p) ? *p : '_');
      tb_cat(tb, "_unit");

      const char *nth = strrchr(istr(vlog_ident(pack)), '$');
      if (nth != NULL && strcmp(nth, "$1") != 0)
         tb_printf(tb, "_%s", nth + 1);

      name = ident_new(tb_get(tb));
   }

   bool used = hset_contains(ctx->packages->names, name);
   for (int i = 0; !used && i < ctx->nroots; i++) {
      tree_t vhdl = tree_from_object(ctx->roots[i]);
      vlog_node_t vlog = vlog_from_object(ctx->roots[i]);
      if (vhdl != NULL)
         used = ident_rfrom(tree_ident(vhdl), '.') == name;
      else if (vlog != NULL)
         used = vlog_ident2(vlog) == name;
   }

   if (used) {
      // Package with the same name in another library
      if (vlog_kind(pack) == V_PACKAGE
          && strchr(istr(vlog_ident(pack)), '-') != NULL
          && vlog_kind(vlog_decl(pack, 0)) == V_CLASS_DECL) {
         // See create_spec_unit in the parser
         vlog_node_t class = vlog_decl(pack, 0);
         diag_t *d = diag_new(DIAG_WARN, vlog_loc(class));
         diag_printf(d, "class %pQ was stored in more than one library",
                     vlog_ident(class));
         diag_hint(d, vlog_loc(class), "each of them has its own static "
                   "members");
         diag_emit(d);
      }

      ident_t lib = ident_until(vlog_ident(pack), '.');
      name = ident_uniq("%s_%s", istr(name), istr(lib));
   }

   hset_insert(ctx->packages->names, name);
   return name;
}

static void elab_verilog_package(vlog_node_t pack, const elab_ctx_t *ctx)
{
   // Create a block at the top of the hierarchy with the variables of a
   // package or compilation unit scope.  The initial values may use the
   // variables of other packages so these must be elaborated first.

   if (hset_contains(ctx->packages->visited, pack))
      return;

   elab_verilog_packages(pack, ctx);

   if (!vlog_has_package_vars(pack))
      return;

   while (ctx->parent != NULL)
      ctx = ctx->parent;

   ident_t label = elab_package_name(pack, ctx);

   elab_ctx_t new_ctx = {
      .dotted  = ident_prefix(ctx->dotted, label, '.'),
      .library = lib_require(ident_until(vlog_ident(pack), '.')),
      .cloned  = vlog_package_unit(pack),
   };
   elab_inherit_context(&new_ctx, ctx);

   vlog_node_t body = vlog_new(V_INST_BODY);
   vlog_set_ident(body, new_ctx.cloned);
   vlog_set_ident2(body, label);
   vlog_set_flags(body, VLOG_F_PACKAGE);
   vlog_set_loc(body, vlog_loc(pack));

   const int ndecls = vlog_decls(pack);
   for (int i = 0; i < ndecls; i++)
      vlog_add_decl(body, vlog_decl(pack, i));

   tree_t wrap = tree_new(T_VERILOG);
   tree_set_loc(wrap, vlog_loc(pack));
   tree_set_ident(wrap, vlog_ident(pack));
   tree_set_vlog(wrap, body);

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, label);
   tree_set_loc(b, vlog_loc(pack));
   new_ctx.out = b;

   elab_push_scope(wrap, &new_ctx);
   vlog_trans(body, b);
   vlog_lower_instance(ctx->mir, body, NULL, b);
   elab_lower(b, &new_ctx);

   APUSH(ctx->packages->blocks, b);
}

static void elab_verilog_package_cb(vlog_node_t v, void *arg)
{
   switch (vlog_kind(v)) {
   case V_IMPORT_DECL:
      if (vlog_has_ref(v))
         elab_verilog_package(vlog_ref(v), arg);
      break;
   case V_REF:
      if (vlog_has_ref(v) && vlog_is_package_var(vlog_ref(v)))
         elab_verilog_package(vlog_package_of(vlog_ref(v)), arg);
      break;
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_CLASS_NEW:
   case V_CLASS_DECL:
      if (vlog_has_type(v)) {
         // Also for a class which extends another
         vlog_node_t type = vlog_get_type(vlog_type(v));
         if (type != NULL && vlog_kind(type) == V_CLASS_DECL
             && (vlog_flags(type) & VLOG_F_PACKAGE))
            elab_verilog_package(vlog_package_of(type), arg);
      }
      break;
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         if (vlog_flags(d) & VLOG_F_PACKAGE)
            elab_verilog_package(vlog_package_of(d), arg);
      }
      break;
   default:
      break;
   }
}

static void elab_verilog_packages(vlog_node_t v, const elab_ctx_t *ctx)
{
   // Elaborate the packages that are used by a module or another package

   if (hset_contains(ctx->packages->visited, v))
      return;

   hset_insert(ctx->packages->visited, v);
   vlog_visit(v, elab_verilog_package_cb, (void *)ctx);
}

static ident_t elab_verilog_dotted(ident_t label, const elab_ctx_t *ctx)
{
   // This name must be unique as the code of the scope is found with it
   // but an escaped identifier can contain a dot

   ident_t name = ident_prefix(ctx->dotted, label, '.');

   if (hset_contains(ctx->names, name))
      name = ident_uniq("%s@", istr(name));

   hset_insert(ctx->names, name);
   return name;
}

static void elab_verilog_module(tree_t comp, ident_t label, vlog_node_t mod,
                                vlog_node_t list, vlog_node_t inst, int nth,
                                const elab_ctx_t *ctx)
{
   if (ctx->depth >= MAX_VLOG_DEPTH) {
      // Other instances could need a very long time to reach the same
      // depth
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(inst ?: mod));
      diag_printf(d, "maximum instantiation depth of %d reached",
                  MAX_VLOG_DEPTH);
      diag_hint(d, NULL, "this is likely caused by unbounded recursion");
      diag_emit(d);
      fatal_exit(EXIT_FAILURE);
   }

   ident_t ndotted = elab_verilog_dotted(label, ctx);

   // A nested module can use the names in the enclosing module so it is
   // elaborated like a generate block
   const bool nested =
      vlog_kind(mod) == V_MODULE && (vlog_flags(mod) & VLOG_F_NESTED);

   elab_ctx_t new_ctx = {
      .dotted  = ndotted,
      .library = lib_require(ident_until(vlog_ident(mod), '.')),
      .interfaces = elab_has_interface_ports(mod),
      .module = mod,
      .nested = nested,
   };
   elab_inherit_context(&new_ctx, ctx);

   vlog_node_t orig = mod;

   if (!nested && (mod = elab_bound_module(mod, &new_ctx)) == NULL)
      return;

   elab_verilog_packages(mod, ctx);

   const bool has_hrefs =
      nested || mod != orig || (vlog_global_flags(orig) & VLOG_GF_HIER_REF);

   if (vlog_has_type_params(mod)) {
      vlog_node_t full =
         elab_interface_types(mod, list, inst, nth, label, ctx, &new_ctx);
      if (full == NULL)
         return;

      const elab_special_t *es = elab_type_params(mod, full, ctx);
      if (es == NULL)
         return;

      mod = es->module;
      list = es->list;
   }

   if (!nested)
      mod = elab_static_locals(mod, ctx);

   // The block has the location of the instance as for VHDL
   const loc_t *loc = inst != NULL ? vlog_loc(inst) : NULL;
   if (loc == NULL || loc_invalid_p(loc))
      loc = tree_loc(ctx->out);

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, label);
   tree_set_loc(b, loc);

   tree_add_stmt(ctx->out, b);
   new_ctx.out = b;

   mod_cache_t *mc = elab_cached_module(vlog_to_object(mod), &new_ctx);
   mc->count++;

   // The copies for different type parameters have the same name
   mod_cache_t *mc0 = elab_cached_module(vlog_to_object(orig), &new_ctx);

   defparam_list_t defparams = AINIT;
   elab_match_defparams(label, ctx, &defparams);

   if (defparams.count > 0)
      new_ctx.defparams = &defparams;

   // The delays and timing checks are annotated by the simulation, see
   // src/rt/annotate.c
   if (ctx->sdf != NULL) {
      sdf_cell_t *cells[16];
      elab_sdf_cells(ctx, elab_sdf_instance_path(&new_ctx),
                     ident_rfrom(vlog_ident(mod), '.'), cells,
                     ARRAY_LEN(cells));
   }

   if (ctx->sdf != NULL || (vlog_global_flags(orig) & VLOG_GF_SDF))
      opt_set_int(OPT_SDF_ANNOTATE, 1);

   // The body is specific to the interface instances it is connected to
   const bool has_ifaces = elab_has_interface_ports(mod);
   // or to the instance above which declares a subroutine it calls
   const bool upward = !!(vlog_global_flags(orig) & VLOG_GF_UPWARD_CALL);
   const bool shared =
      defparams.count == 0 && !upward && !has_ifaces && !nested
      && !elab_override_params(mod, NULL, list, label, ctx);

   // The names in the generate blocks must have the same meaning in all
   // the instances and coverage is collected separately for each
   new_ctx.shared =
      shared && !has_hrefs && !new_ctx.interfaces && cover_is_null(ctx->cscope);

   bool fresh = false;
   elab_instance_t *ei = NULL;
   if (shared)
      ei = ghash_get(mc->instances, list);

   if (!elab_can_clone_instance(ei, &new_ctx)) {
      fresh = true;

      ident_t id;
      if (nested)
         id = ident_prefix(ndotted, vlog_ident2(mod), '%');
      else
         id = ident_sprintf("%s#%d", istr(vlog_ident(mod)), mc0->unique);

      ei = pool_calloc(ctx->pool, sizeof(elab_instance_t));
      ei->body = vlog_new_instance(mod, list, id);
      ei->first = b;

      elab_own_defparams(mod, ei->body);

      if (defparams.count > 0)
         elab_apply_defparams(mod, ei->body, &defparams);

      elab_override_params(mod, ei->body, list, label, ctx);

      if (upward)
         elab_unit_calls(ei->body, &new_ctx);

      ei->wrap = tree_new(T_VERILOG);
      tree_set_loc(ei->wrap, vlog_loc(mod));
      tree_set_ident(ei->wrap, vlog_ident(mod));
      tree_set_vlog(ei->wrap, ei->body);

      if (has_ifaces) {
         vlog_fold(ei->body, ctx->mir, ctx->jit);   // Ranges of the ports

         new_ctx.cloned = id;
         elab_push_scope(ei->wrap, &new_ctx);

         elab_interface_ports(mod, ei->body, inst, nth, &new_ctx);

         if (elab_new_errors(&new_ctx) > 0) {
            ACLEAR(defparams);
            return;
         }

         elab_early_names(ei->body, &new_ctx);
      }

      vlog_fold(ei->body, ctx->mir, ctx->jit);

      if (has_hrefs)
         elab_local_names(ei->body, &new_ctx);

      ei->block = tree_new(T_BLOCK);
      tree_set_loc(ei->block, vlog_loc(list));
      tree_set_ident(ei->block, ndotted);

      elab_split_gate_arrays(ei->body);
      vlog_trans(ei->body, ei->block);

      vlog_lower_instance(ctx->mir, ei->body, nested ? ctx->cloned : NULL,
                          ei->block);

      if (shared)
         ghash_put(mc->instances, list, ei);   // Shared with other instances

      mc0->unique++;
   }

   new_ctx.cloned = vlog_ident(ei->body);

   if (!has_ifaces)
      elab_push_scope(ei->wrap, &new_ctx);

   if (comp != NULL) {
      tree_t bind = elab_mixed_binding(comp, ei);
      if (bind != NULL)
         elab_ports(ei->block, bind, &new_ctx);
   }
   else
      elab_verilog_ports(mod, list, inst, nth, ei, &new_ctx);

   if (elab_new_errors(&new_ctx) == 0) {
      elab_decls(ei->block, &new_ctx);
      elab_verilog_processes(ei->body, &new_ctx);
   }

   if (nested) {
      // It can assign variables of the enclosing module
      if ((new_ctx.drivers = ctx->drivers) != NULL)
         vlog_drivers_add(new_ctx.drivers, ei->body);
   }
   else if (fresh) {
      new_ctx.drivers = vlog_drivers_new(ctx->mir, ctx->jit);
      vlog_drivers_add(new_ctx.drivers, ei->body);
   }

   if (elab_new_errors(&new_ctx) == 0)
      elab_lower(b, &new_ctx);

   if (fresh && new_ctx.scope != NULL && has_hrefs) {
      const elab_href_t href = { ei->body, new_ctx.scope };
      APUSH(*ctx->hrefs, href);
   }

   if (elab_new_errors(&new_ctx) == 0)
      elab_verilog_sub_blocks(ei->body, &new_ctx);

   elab_pop_scope(&new_ctx);


   if (nested && new_ctx.drivers != NULL)
      vlog_drivers_remove(new_ctx.drivers, ei->body);
   else if (new_ctx.drivers != NULL)
      vlog_drivers_free(new_ctx.drivers);

   ACLEAR(defparams);
}

static vlog_node_t elab_primitive_list(vlog_node_t v)
{
   // The syntax does not tell the delays of a primitive from the parameters
   // of a module: convert these now that the kind of the unit is known

   const int nparams = vlog_params(v);
   if (nparams == 0)
      return v;

   vlog_node_t list = vlog_new(V_INST_LIST);
   vlog_set_loc(list, vlog_loc(v));
   vlog_set_ident(list, vlog_ident(v));

   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++)
      vlog_add_stmt(list, vlog_stmt(v, i));

   if (nparams > 2) {
      error_at(vlog_loc(v), "an instance of primitive %pQ can have at most two "
               "delays", vlog_ident(v));
      return list;
   }

   int64_t unit = 1, prec = 1;
   if (vlog_has_delay(v)) {
      vlog_node_t scale = vlog_delay(v);
      vlog_get_const(vlog_value(scale), &unit);
      vlog_get_const(vlog_param(scale, 0), &prec);
   }

   vlog_node_t delay = vlog_new(V_DELAY_CONTROL);
   vlog_set_loc(delay, vlog_loc(v));

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_has_ident(p) || !vlog_has_value(p)
          || is_data_type(vlog_value(p))) {
         error_at(vlog_loc(p), "primitive %pQ does not have parameters",
                  vlog_ident(v));
         return list;
      }

      vlog_node_t value = vlog_scale_delay(vlog_value(p), unit, prec);
      if (i == 0)
         vlog_set_value(delay, value);
      else
         vlog_add_param(delay, value);
   }

   vlog_set_delay(list, delay);
   return list;
}

static void elab_verilog_instance_list(vlog_node_t v, const elab_ctx_t *ctx)
{
   ident_t modname = vlog_ident(v);

   object_t *obj = elab_find_verilog_module(modname, ctx);
   if (obj == NULL) {
      error_at(vlog_loc(v), "module %pQ not found in library %pI",
               modname, lib_name(ctx->library));
      return;
   }

   vlog_node_t mod = vlog_from_object(obj);
   if (mod == NULL) {
      error_at(&obj->loc, "unit %pI is not a Verilog module",
               tree_ident(tree_from_object(obj)));
      return;
   }
   else if (vlog_kind(mod) == V_PACKAGE) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "%pQ is a package and not a module", modname);
      diag_hint(d, vlog_loc(mod), "declared here");
      diag_emit(d);
      return;
   }
   else if (vlog_ident2(mod) != modname) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "name of Verilog module %pQ in library unit %pI "
                  "does not match name %pQ in module instance %pQ",
                  vlog_ident2(mod), vlog_ident(mod), modname,
                  vlog_ident(vlog_stmt(v, 0)));
      diag_hint(d, NULL, "this tool does not preserve case sensitivity "
                "in module names");
      diag_emit(d);
      return;
   }

   if (vlog_kind(mod) == V_PRIMITIVE)
      v = elab_primitive_list(v);

   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t inst = vlog_stmt(v, i);
      assert(vlog_kind(inst) == V_MOD_INST);

      if (vlog_ranges(inst) == 0) {
         elab_verilog_module(NULL, vlog_ident(inst), mod, v, inst, 0, ctx);
         continue;
      }

      vlog_node_t r = vlog_range(inst, 0);

      int64_t left, right;
      if (vlog_size(r) == 0 || !vlog_bounds(r, &left, &right)) {
         error_at(vlog_loc(r), "range of instance array %pQ is not a constant",
                  vlog_ident(inst));
         continue;
      }

      const int count = vlog_size(r);
      for (int nth = count - 1; nth >= 0; nth--) {
         const int64_t index = left < right ? right - nth : right + nth;
         ident_t label = ident_sprintf("%s[%"PRIi64"]", istr(vlog_ident(inst)),
                                       index);
         elab_verilog_module(NULL, label, mod, v, inst, nth, ctx);
      }
   }
}

static void elab_verilog_block(vlog_node_t v, const elab_ctx_t *ctx)
{
   ident_t id = vlog_ident(v);

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, id);
   tree_set_loc(b, vlog_loc(v));

   tree_add_stmt(ctx->out, b);

   ident_t ndotted = elab_verilog_dotted(id, ctx);

   elab_ctx_t new_ctx = {
      .out    = b,
      .dotted = ndotted,
      .generate = true,
      .drivers = ctx->drivers,
      .interfaces = ctx->interfaces,
   };
   elab_inherit_context(&new_ctx, ctx);

   if (ctx->interfaces)
      elab_early_names(v, ctx);

   defparam_list_t defparams = AINIT;
   elab_match_defparams(id, ctx, &defparams);

   if (defparams.count > 0)
      new_ctx.defparams = &defparams;

   new_ctx.shared = ctx->shared && defparams.count == 0;

   elab_block_t *eb = new_ctx.shared ? elab_cached_block(v, ctx) : NULL;
   const bool fresh = eb == NULL;

   vlog_node_t body;
   tree_t wrap, block;
   if (fresh) {
      ident_t id2 = ident_prefix(ctx->dotted, vlog_ident(v), '%');
      body = vlog_new_instance(v, NULL, id2);
      vlog_fold(body, ctx->mir, ctx->jit);

      elab_local_names(body, &new_ctx);

      wrap = tree_new(T_VERILOG);
      tree_set_ident(wrap, id);
      tree_set_loc(wrap, vlog_loc(body));
      tree_set_vlog(wrap, body);

      block = tree_new(T_BLOCK);
      tree_set_loc(block, vlog_loc(v));
      tree_set_ident(block, ndotted);

      elab_split_gate_arrays(body);
      vlog_trans(body, block);
      vlog_lower_instance(ctx->mir, body, ctx->cloned, block);

      if (new_ctx.shared) {
         eb = elab_cache_block(v, ctx);
         eb->body  = body;
         eb->wrap  = wrap;
         eb->block = block;
      }
   }
   else {
      body  = eb->body;
      wrap  = eb->wrap;
      block = eb->block;
   }

   new_ctx.cloned = vlog_ident(body);

   elab_push_scope(wrap, &new_ctx);

   elab_decls(block, &new_ctx);
   elab_verilog_processes(body, &new_ctx);

   if (ctx->drivers != NULL)
      vlog_drivers_add(ctx->drivers, body);

   elab_lower(b, &new_ctx);

   if (fresh) {
      const elab_href_t href = { body, new_ctx.scope };
      APUSH(*ctx->hrefs, href);
   }

   if (elab_new_errors(&new_ctx) == 0)
      elab_verilog_sub_blocks(body, &new_ctx);

   if (ctx->drivers != NULL)
      vlog_drivers_remove(ctx->drivers, body);

   elab_pop_scope(&new_ctx);

   ACLEAR(defparams);
}

static void *elab_verilog_for_generate_test_cb(jit_scalar_t *args, void *ctx)
{
   const uint64_t abits = args[0].integer;
   const uint64_t bbits = args[1].integer;
   return (void *)(uintptr_t)(abits == 1 && bbits == 0);
}

static void *elab_verilog_for_generate_index_cb(jit_scalar_t *args, void *ctx)
{
   const uint64_t abits = args[0].integer;
   const uint64_t bbits = args[1].integer;

   (void)bbits;   // TODO: check not X/Z

   int32_t *index = ctx;
   *index = abits;

   return NULL;
}

static void elab_verilog_if_generate(vlog_node_t v, const elab_ctx_t *ctx)
{
   const int nconds = vlog_conds(v);

   elab_block_t *eb = elab_cached_block(v, ctx);
   if (eb != NULL) {
      if (eb->taken < nconds)
         elab_verilog_sub_blocks(vlog_cond(v, eb->taken), ctx);
      return;
   }
   else if (ctx->shared) {
      eb = elab_cache_block(v, ctx);
      eb->taken = nconds;
   }

   void *context = *mptr_get(ctx->scope->privdata);

   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);

      if (vlog_has_value(c)) {
         mir_unit_t *test = vlog_lower_thunk(ctx->mir, ctx->cloned,
                                             vlog_value(c));
         bool taken = jit_call_thunk2(ctx->jit, test, context,
                                      elab_verilog_for_generate_test_cb,
                                      NULL) != NULL;
         mir_unit_free(test);

         if (!taken)
            continue;
      }

      if (eb != NULL)
         eb->taken = i;

      // First true condition (or else branch): elaborate its contents
      elab_verilog_sub_blocks(c, ctx);
      return;
   }
}

static void elab_check_genvar_expr_cb(vlog_node_t v, void *context)
{
   bool *error = context;
   if (!vlog_has_ref(v) || *error)
      return;

   vlog_node_t d = vlog_ref(v);
   switch (vlog_kind(d)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
      {
         diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(v));
         diag_printf(diag, "cannot reference %s %pQ in constant expression",
                     vlog_kind(d) == V_VAR_DECL ? "variable" : "net",
                     vlog_ident(d));
         diag_hint(diag, vlog_loc(d), "%pQ declared here", vlog_ident(d));
         diag_emit(diag);
         *error = true;
      }
      break;
   default:
      break;
   }
}

static void elab_verilog_for_generate(vlog_node_t v, const elab_ctx_t *ctx)
{
   elab_block_t *eb = elab_cached_block(v, ctx);
   if (eb != NULL) {
      for (int i = 0; i < eb->ncopies; i++)
         elab_verilog_block(eb->copies[i], ctx);
      return;
   }

   // The functions for the size of an object were already evaluated
   bool error = false;
   vlog_visit_only(vlog_left(v), elab_check_genvar_expr_cb, &error, V_REF);
   vlog_visit_only(vlog_value(v), elab_check_genvar_expr_cb, &error, V_REF);
   vlog_visit_only(vlog_right(v), elab_check_genvar_expr_cb, &error, V_REF);
   if (error)
      return;

   mir_unit_t *init = vlog_lower_thunk(ctx->mir, ctx->cloned, vlog_left(v));
   mir_unit_t *test = vlog_lower_thunk(ctx->mir, ctx->cloned, vlog_value(v));
   mir_unit_t *step = vlog_lower_thunk(ctx->mir, ctx->cloned, vlog_right(v));

   void *context = *mptr_get(ctx->scope->privdata);

   jit_call_thunk2(ctx->jit, init, context, NULL, NULL);

   vlog_node_t genvar = vlog_ref(vlog_target(vlog_stmt(vlog_left(v), 0)));
   assert(vlog_kind(genvar) == V_GENVAR_DECL);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_ident(ref, vlog_ident(genvar));
   vlog_set_ref(ref, genvar);
   vlog_set_loc(ref, vlog_loc(genvar));

   mir_unit_t *get_var = vlog_lower_thunk(ctx->mir, ctx->cloned, ref);

   vlog_node_t s0 = vlog_stmt(v, 0);
   assert(vlog_kind(s0) == V_GEN_BLOCK);

   ihash_t *seen = ihash_new(16);
   SCOPED_A(vlog_node_t) copies = AINIT;

   while (jit_call_thunk2(ctx->jit, test, context,
                          elab_verilog_for_generate_test_cb, NULL)) {
      int32_t index;
      jit_call_thunk2(ctx->jit, get_var, context,
                      elab_verilog_for_generate_index_cb, &index);

      // See 1800-2023 section 27.4
      const uint64_t key = (uint32_t)index;
      if (ihash_get(seen, key) != NULL)
         fatal_at(vlog_loc(v), "genvar %pQ has the value %d more than once in "
                  "this loop", ident_rfrom(vlog_ident(genvar), '.')
                  ?: vlog_ident(genvar), index);

      ihash_put(seen, key, genvar);

      vlog_node_t copy = vlog_generate_instance(s0, genvar, index, ctx->dotted);
      vlog_fold(copy, ctx->mir, ctx->jit);

      APUSH(copies, copy);

      elab_verilog_block(copy, ctx);

      jit_call_thunk2(ctx->jit, step, context, NULL, NULL);
   }

   if (ctx->shared) {
      eb = elab_cache_block(v, ctx);
      eb->ncopies = copies.count;
      if (copies.count > 0) {
         const size_t size = copies.count * sizeof(vlog_node_t);
         eb->copies = pool_malloc(ctx->pool, size);
         memcpy(eb->copies, copies.items, size);
      }
   }

   ihash_free(seen);
   mir_unit_free(get_var);
   mir_unit_free(init);
   mir_unit_free(test);
   mir_unit_free(step);
}

static void elab_verilog_message(vlog_node_t v, const elab_ctx_t *ctx)
{
   // Elaboration system task, see 1800-2023 section 20.11

   ident_t id = vlog_ident(v), scope = ident_from(ctx->dotted, '.');

   LOCAL_TEXT_BUF tb = tb_new();
   if (!vlog_fold_message(v, ctx->mir, ctx->jit, istr(scope), tb))
      return;

   diag_level_t level = DIAG_ERROR;
   if (icmp(id, "$fatal"))
      level = DIAG_FATAL;
   else if (icmp(id, "$warning"))
      level = DIAG_WARN;
   else if (icmp(id, "$info"))
      level = DIAG_NOTE;

   diag_t *d = diag_new(level, vlog_loc(v));
   if (tb_len(tb) > 0)
      diag_write(d, tb_get(tb), tb_len(tb));
   else
      diag_printf(d, "%s in %s", istr(id), istr(scope));
   diag_hint(d, vlog_loc(v), "while elaborating %s", istr(scope));
   diag_emit(d);
}

static int elab_shared_gate_output(vlog_node_t v)
{
   // Returns the number of gates in an array which all drive the same net
   // or zero

   if (vlog_kind(v) != V_GATE_INST || vlog_ranges(v) == 0
       || vlog_kind(vlog_target(v)) == V_CONCAT)
      return 0;

   switch (vlog_subkind(v)) {
   case V_GATE_TRAN:
   case V_GATE_RTRAN:
   case V_GATE_TRANIF0:
   case V_GATE_TRANIF1:
   case V_GATE_RTRANIF0:
   case V_GATE_RTRANIF1:
      return 0;
   default:
      break;
   }

   int64_t left, right;
   if (!vlog_bounds(vlog_range(v, 0), &left, &right))
      return 0;

   const unsigned ninst = vlog_size(vlog_range(v, 0));
   if (ninst == 1) {
      // See 1800-2023 section 28.3.6
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         vlog_node_t p = vlog_param(v, i);
         if (vlog_kind(p) == V_STRENGTH || vlog_width(p) <= 1)
            continue;

         rule_at(vlog_loc(p), "the array of gates %pQ has one instance but "
                 "this terminal has %u bits", vlog_ident(v), vlog_width(p));
         break;
      }
   }

   if (ninst == 1 || vlog_width(vlog_target(v)) != 1)
      return 0;

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) != V_STRENGTH && vlog_width(p) != 1
          && vlog_width(p) != ninst)
         return 0;   // There is an error when this is lowered
   }

   return ninst;
}

static void elab_split_gate(vlog_node_t body, vlog_node_t v, int ninst)
{
   // Every gate has its own driver, see 1800-2023 section 28.3.6

   const int nparams = vlog_params(v);
   for (int i = 0; i < ninst; i++) {
      vlog_node_t g = vlog_new(V_GATE_INST);
      vlog_set_loc(g, vlog_loc(v));
      vlog_set_ident(g, ident_sprintf("%s[%d]", istr(vlog_ident(v)), i));
      vlog_set_subkind(g, vlog_subkind(v));
      vlog_set_target(g, vlog_target(v));
      if (vlog_has_delay(v))
         vlog_set_delay(g, vlog_delay(v));

      for (int j = 0; j < nparams; j++) {
         vlog_node_t p = vlog_param(v, j);
         if (vlog_kind(p) != V_STRENGTH && vlog_width(p) != 1) {
            vlog_node_t bit = vlog_slice(p, i, 1);
            if (bit == NULL) {
               vlog_node_t pos = vlog_new(V_NUMBER);
               vlog_set_loc(pos, vlog_loc(p));
               vlog_set_number(pos, number_from_int(i));

               bit = vlog_new(V_BINARY);
               vlog_set_loc(bit, vlog_loc(p));
               vlog_set_subkind(bit, V_BINARY_SHIFT_RL);
               vlog_set_left(bit, p);
               vlog_set_right(bit, pos);
            }
            p = bit;
         }

         vlog_add_param(g, p);
      }

      vlog_add_stmt(body, g);
   }
}

static void elab_split_gate_arrays(vlog_node_t body)
{
   bool found = false;
   const int nstmts = vlog_stmts(body);
   for (int i = 0; !found && i < nstmts; i++)
      found = elab_shared_gate_output(vlog_stmt(body, i)) > 0;

   if (!found)
      return;

   vlog_node_t *stmts LOCAL = xmalloc_array(nstmts, sizeof(vlog_node_t));
   for (int i = 0; i < nstmts; i++)
      stmts[i] = vlog_stmt(body, i);

   vlog_trim_stmts(body);

   for (int i = 0; i < nstmts; i++) {
      const int ninst = elab_shared_gate_output(stmts[i]);
      if (ninst > 0)
         elab_split_gate(body, stmts[i], ninst);
      else
         vlog_add_stmt(body, stmts[i]);
   }
}

static void elab_verilog_process(vlog_node_t v, const elab_ctx_t *ctx)
{
   tree_t w = tree_new(T_VERILOG);
   tree_set_ident(w, vlog_ident(v));
   tree_set_loc(w, vlog_loc(v));
   tree_set_vlog(w, v);

   tree_add_stmt(ctx->out, w);
}

static void elab_verilog_processes(vlog_node_t v, const elab_ctx_t *ctx)
{
   const int nstmts = vlog_stmts(v);

   // In the same order as in vlog_trans
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(v, i);
      if (vlog_is_virtual_init(s))
         elab_verilog_process(s, ctx);
   }

   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(v, i);

      switch (vlog_kind(s)) {
      case V_ALWAYS:
         if (opt_get_int(OPT_NO_ASSERTIONS) && vlog_is_check(s))
            break;
         // Fall-through
      case V_INITIAL:
      case V_FINAL:
      case V_ASSIGN:
      case V_UDP_TABLE:
      case V_GATE_INST:
         if (!vlog_is_virtual_init(s))
            elab_verilog_process(s, ctx);
         break;
      case V_SPECIFY:
         {
            int n_stmts = vlog_stmts(s);
            for (int i = 0; i < n_stmts; i++) {
               vlog_node_t stmt = vlog_stmt(s, i);

               if (vlog_kind(stmt) == V_TCHECK) {
                  tree_t wrap = tree_new(T_VERILOG);
                  tree_set_loc(wrap, vlog_loc(stmt));
                  tree_set_vlog(wrap, stmt);
                  tree_add_stmt(ctx->out, wrap);
               }
            }
         }
         break;
      case V_INST_LIST:
      case V_GEN_BLOCK:
      case V_IF_GENERATE:
      case V_FOR_GENERATE:
      case V_DEFPARAM:
      case V_BIND:
      case V_NESTED:
      case V_ASSERT:    // Concurrent assertions which are not checked
      case V_ASSUME:
      case V_COVER:
         break;
      case V_SYS_TCALL:
         elab_verilog_message(s, ctx);
         break;
      default:
         fatal_at(vlog_loc(s), "sorry, this Verilog statement is not "
                  "currently supported");
      }
   }
}

static elab_defparam_t *elab_new_defparam(vlog_node_t v,
                                          const elab_ctx_t *ctx)
{
   vlog_node_t target = vlog_target(v);
   assert(vlog_kind(target) == V_HIER_REF);

   unsigned npath = 1;
   for (vlog_node_t mr = vlog_value(target); vlog_has_value(mr);
        mr = vlog_value(mr))
      npath++;

   ident_t *path = pool_calloc(ctx->pool, npath * sizeof(ident_t));

   vlog_node_t mr = vlog_value(target);
   for (int pos = npath - 1; pos >= 0; pos--) {
      if ((path[pos] = vlog_mod_ref_name(mr)) == NULL)
         return NULL;
      else if (pos > 0)
         mr = vlog_value(mr);
   }

   elab_defparam_t *dp = pool_calloc(ctx->pool, sizeof(elab_defparam_t));
   dp->node  = v;
   dp->path  = path;
   dp->npath = npath;

   // A name starting with an enclosing scope refers to the same place if
   // the other scopes up to this one follow
   ident_t names[64];
   int depth = 0;
   for (const elab_ctx_t *it = ctx;
        it->parent != NULL && depth < ARRAY_LEN(names); it = it->parent) {
      names[depth++] = tree_ident(it->out);

      bool match = path[0] == names[depth - 1]
         || (!it->generate && it->module != NULL
             && vlog_ident2(it->module) == path[0]);

      for (int i = 1; match && i < depth; i++)
         match = i < npath && path[i] == names[depth - 1 - i];

      if (match && depth == npath && !it->generate && it == ctx)
         return NULL;   // See elab_own_defparams
      else if (match && depth < npath) {
         dp->path += depth;
         dp->npath -= depth;
         break;
      }
   }

   return dp;
}

static void elab_verilog_sub_blocks(vlog_node_t v, const elab_ctx_t *ctx)
{
   defparam_list_t defparams = AINIT;
   elab_ctx_t sub_ctx;

   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(v, i);
      if (vlog_kind(s) != V_DEFPARAM)
         continue;
      else if (defparams.count == 0 && ctx->defparams != NULL) {
         for (int j = 0; j < ctx->defparams->count; j++)
            APUSH(defparams, ctx->defparams->items[j]);
      }

      elab_defparam_t *dp = elab_new_defparam(s, ctx);
      if (dp != NULL) {
         const defparam_entry_t e = { dp, 0 };
         APUSH(defparams, e);
      }
   }

   if (defparams.count > 0) {
      // Parameter overrides declared in this scope
      sub_ctx = *ctx;
      sub_ctx.defparams = &defparams;
      ctx = &sub_ctx;
   }

   // Interfaces are elaborated first as the ports of the other instances
   // can be connected to them
   LOCAL_BIT_MASK done;
   mask_init(&done, nstmts);

   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(v, i);
      if (vlog_kind(s) != V_INST_LIST)
         continue;

      object_t *obj = elab_find_verilog_module(vlog_ident(s), ctx);
      vlog_node_t mod = obj != NULL ? vlog_from_object(obj) : NULL;
      if (mod != NULL && vlog_is_interface(mod)) {
         elab_verilog_instance_list(s, ctx);
         mask_set(&done, i);
      }
   }

   if (mask_popcount(&done) > 0) {
      if (ctx != &sub_ctx) {
         sub_ctx = *ctx;
         ctx = &sub_ctx;
      }

      sub_ctx.interfaces = true;

      for (int i = 0; i < nstmts; i++) {
         vlog_node_t s = vlog_stmt(v, i);
         switch (vlog_kind(s)) {
         case V_INST_LIST:
         case V_IF_GENERATE:
         case V_FOR_GENERATE:
            elab_early_names(s, ctx);
            break;
         default:
            break;
         }
      }
   }

   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(v, i);

      const vlog_kind_t kind = vlog_kind(s);
      switch (kind) {
      case V_INST_LIST:
         if (!mask_test(&done, i))
            elab_verilog_instance_list(s, ctx);
         break;
      case V_GEN_BLOCK:
         elab_verilog_block(s, ctx);
         break;
      case V_IF_GENERATE:
         elab_verilog_if_generate(s, ctx);
         break;
      case V_FOR_GENERATE:
         elab_verilog_for_generate(s, ctx);
         break;
      default:
         break;
      }
   }

   for (int i = 0; i < defparams.count; i++) {
      const defparam_entry_t e = defparams.items[i];
      if (e.depth == 0 && e.defparam->uses == 0) {
         vlog_node_t target = vlog_target(e.defparam->node);
         error_at(vlog_loc(target), "cannot find instance for parameter "
                  "override of %pQ", vlog_ident(target));
      }
   }

   ACLEAR(defparams);
}

static inline tree_t elab_eval_expr(tree_t t, const elab_ctx_t *ctx);

static bool elab_is_logic_type(type_t type)
{
   // Types of generics that give a value to a Verilog parameter bit by bit

   if (type_is_array(type)) {
      if (dimension_of(type) != 1)
         return false;

      type = type_elem(type);
   }

   return type_eq(type, std_type(NULL, STD_BIT))
      || type_eq(type, ieee_type(IEEE_STD_ULOGIC));
}

static char elab_logic_char(tree_t cg, tree_t value)
{
   tree_t lit = tree_kind(value) == T_REF ? tree_ref(value) : value;
   if (tree_kind(lit) != T_ENUM_LIT)
      fatal_at(tree_loc(value), "value of generic %pI cannot be folded to a "
               "constant", tree_ident(cg));

   switch (ident_char(tree_ident(lit), 1)) {
   case '0': case 'L': return '0';
   case '1': case 'H': return '1';
   case 'Z':           return 'z';
   default:            return 'x';
   }
}

static number_t elab_logic_generic(tree_t cg, tree_t value)
{
   LOCAL_TEXT_BUF tb = tb_new();

   if (tree_kind(value) == T_STRING) {
      const int nchars = tree_chars(value);
      if (nchars == 0)
         fatal_at(tree_loc(value), "value of generic %pI for a Verilog "
                  "parameter is a null array", tree_ident(cg));

      tb_printf(tb, "%d'b", nchars);
      for (int i = 0; i < nchars; i++)
         tb_append(tb, elab_logic_char(cg, tree_char(value, i)));
   }
   else
      tb_printf(tb, "1'b%c", elab_logic_char(cg, value));

   return number_new(tb_get(tb), tree_loc(value));
}

static vlog_node_t elab_mixed_generics(tree_t comp, vlog_node_t mod,
                                       const elab_ctx_t *ctx)
{
   vlog_node_t stmt = vlog_new(V_MOD_INST);
   vlog_set_ident(stmt, vlog_ident2(mod));
   vlog_set_loc(stmt, tree_loc(comp));

   vlog_node_t list = vlog_new(V_INST_LIST);
   vlog_set_ident(list, vlog_ident2(mod));
   vlog_add_stmt(list, stmt);
   vlog_set_loc(list, tree_loc(comp));

   const int vhdl_ngenerics = tree_generics(comp);
   const int vlog_ndecls = vlog_decls(mod);

   LOCAL_BIT_MASK have;
   mask_init(&have, vhdl_ngenerics);

   bool named = vlog_has_type_params(mod);   // These use the default
   for (int i = 0; i < vlog_ndecls; i++) {
      vlog_node_t d = vlog_decl(mod, i);
      if (vlog_kind(d) != V_PARAM_DECL)
         continue;

      ident_t name = vlog_ident(d);

      tree_t cg = NULL;
      int cpos = -1;
      for (int j = 0; j < vhdl_ngenerics; j++) {
         tree_t gj = tree_generic(comp, j);
         if (ident_casecmp(tree_ident(gj), name)) {
            cg = gj;
            mask_set(&have, (cpos = j));
            break;
         }
      }

      if (cg == NULL && vlog_has_value(d)) {
         named = true;
         continue;
      }
      else if (cg == NULL) {
         error_at(tree_loc(comp), "missing matching VHDL generic declaration "
                  "for Verilog parameter %pQ with no default value in "
                  "component %pI", name, tree_ident(comp));
         return NULL;
      }

      type_t ctype = tree_type(cg);
      type_t itype = std_type(NULL, STD_INTEGER);
      type_t stype = std_type(NULL, STD_STRING);

      const bool is_string = type_eq(ctype, stype);

      if (!is_string && !type_eq(ctype, itype)
          && !type_eq(ctype, std_type(NULL, STD_REAL))
          && !type_eq(ctype, std_type(NULL, STD_BOOLEAN))
          && !elab_is_logic_type(ctype)) {
         error_at(tree_loc(cg), "generic %pI should have type %pT to match "
                  "corresponding Verilog parameter", tree_ident(cg), itype);
         return NULL;
      }

      tree_t value = find_generic_map(ctx->out, cpos, cg);
      if (value == NULL)
         fatal_at(tree_loc(ctx->out), "cannot get value of generic %pI",
                  tree_ident(cg));

      if (tree_kind(value) == T_OPEN && tree_has_value(cg))
         value = tree_value(cg);   // Use the default value from the component

      if (!is_literal(value) && ctx->scope != NULL) {
         // For example a generate parameter or an expression with one
         value = elab_eval_expr(make_ref(cg), ctx);
      }

      number_t n = {};
      double dval;
      bool bval;
      if (is_string) {
         if (tree_kind(value) != T_STRING)
            fatal_at(tree_loc(value), "value of string generic %pI is not "
                     "a string literal", tree_ident(cg));

         const int nchars = tree_chars(value);
         char *bytes LOCAL = xmalloc(nchars);
         for (int j = 0; j < nchars; j++)
            bytes[j] = assume_int(tree_char(value, j));

         n = number_from_string(bytes, nchars);
      }
      else if (elab_is_logic_type(ctype))
         n = elab_logic_generic(cg, value);
      else if (folded_bool(value, &bval))
         n = number_from_int(bval);
      else if (!folded_real(value, &dval))
         n = number_from_int(assume_int(value));

      vlog_node_t num;
      if (type_eq(ctype, std_type(NULL, STD_REAL))) {
         if (!folded_real(value, &dval))
            fatal_at(tree_loc(value), "value of generic %pI cannot be folded "
                     "to a real constant", tree_ident(cg));

         num = vlog_new(V_REAL);
         vlog_set_dval(num, dval);
      }
      else {
         num = vlog_new(V_NUMBER);
         vlog_set_number(num, n);
      }

      vlog_node_t pa = vlog_new(V_PARAM_ASSIGN);
      vlog_set_value(pa, num);
      if (named) vlog_set_ident(pa, vlog_ident(d));

      vlog_add_param(list, pa);
   }

   for (int i = 0; i < vhdl_ngenerics; i++) {
      if (!mask_test(&have, i)) {
         tree_t g = tree_generic(comp, i);
         diag_t *d = diag_new(DIAG_ERROR, tree_loc(g));
         diag_printf(d, "generic %pI not found in Verilog module %pQ",
                     tree_ident(g), vlog_ident2(mod));
         diag_emit(d);
      }
   }

   return list;
}

static void elab_mixed_instance(tree_t inst, tree_t comp, vlog_node_t mod,
                                const elab_ctx_t *ctx)
{
   ident_t ndotted = ident_prefix(ctx->dotted, tree_ident(inst), '.');

   elab_ctx_t new_ctx = {
      .dotted = ndotted,
      .inst   = inst,
   };
   elab_inherit_context(&new_ctx, ctx);

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, tree_ident(inst));
   tree_set_loc(b, tree_loc(inst));

   tree_add_stmt(ctx->out, b);
   new_ctx.out = b;

   elab_push_scope(comp, &new_ctx);
   elab_generics(comp, inst, &new_ctx);
   elab_ports(comp, inst, &new_ctx);

   if (elab_new_errors(&new_ctx) == 0)
      elab_lower(b, &new_ctx);

   vlog_node_t list = elab_mixed_generics(comp, mod, &new_ctx);
   if (list != NULL)
      elab_verilog_module(comp, vlog_ident2(mod), mod, list, NULL, 0,
                          &new_ctx);

   elab_pop_scope(&new_ctx);
}

static bool elab_defer_binding(tree_t gen, tree_t config)
{
   // The bindings of a for-generate statement can be different for each
   // block when there is an index specification.  Save the block
   // configurations until the statement is expanded.

   bool have_index = false;
   const int ndecls = tree_decls(config);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(config, i);
      if (tree_kind(d) == T_BLOCK_CONFIG
          && ident_casecmp(tree_ident(d), tree_ident(gen)))
         have_index |= tree_has_value(d) || tree_ranges(d) > 0;
   }

   if (!have_index)
      return false;

   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(config, i);
      if (tree_kind(d) == T_BLOCK_CONFIG
          && ident_casecmp(tree_ident(d), tree_ident(gen)))
         tree_add_decl(gen, d);
   }

   return true;
}

static void elab_bind_components(tree_t block, tree_t config)
{
   const int nstmts = tree_stmts(block);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(block, i);
      switch (tree_kind(s)) {
      case T_INSTANCE:
         {
            if (tree_class(s) != C_COMPONENT || tree_has_spec(s))
               break;

            tree_t spec = NULL;
            const int ndecls = tree_decls(config);
            for (int j = 0; j < ndecls; j++) {
               tree_t d = tree_decl(config, j);
               if (tree_kind(d) != T_SPEC)
                  continue;
               else if (tree_ident2(d) != tree_ident2(s))
                  continue;

               bool apply = false;
               if (tree_has_ident(d)) {
                  ident_t match = tree_ident(d);
                  if (match == well_known(W_ALL))
                     apply = true;
                  else if (ident_casecmp(match, tree_ident(s)))
                     apply = true;
               }
               else if (spec == NULL)
                  apply = true;

               if (apply) spec = d;
            }

            if (spec != NULL)
               tree_set_spec(s, spec);
         }
         break;

      case T_FOR_GENERATE:
         if (elab_defer_binding(s, config))
            break;
         // Fall-through
      case T_IF_GENERATE:
      case T_BLOCK:
         {
            const int ndecls = tree_decls(config);
            for (int j = 0; j < ndecls; j++) {
               tree_t d = tree_decl(config, j);
               if (tree_kind(d) != T_BLOCK_CONFIG)
                  continue;
               else if (ident_casecmp(tree_ident(d), tree_ident(s))) {
                  if (tree_kind(s) == T_IF_GENERATE)
                     elab_bind_components(tree_cond(s, 0), d);
                  else
                     elab_bind_components(s, d);
                  break;
               }
            }
         }
         break;

      default:
         break;
      }
   }
}

static void elab_cover_block(elab_ctx_t *ctx, tree_t unit)
{
   if (ctx->cover == NULL)
      return;

   tree_t block = ctx->out;
   cover_obj_t parent = ctx->cscope;

   if (ctx->parent != NULL && tree_decls(ctx->parent->out) > 0) {
      tree_t hier = tree_decl(ctx->parent->out, 0);
      assert(tree_kind(hier) == T_HIER);

      if (tree_kind(tree_ref(hier)) == T_COMPONENT) {
         // Collapse this coverage scope with the block for the
         // component above
         block = ctx->parent->out;
         parent = ctx->parent->cscope;
      }
   }

   ident_t block_name = ident_rfrom(tree_ident(unit), '.');

   cover_obj_t parent_inst = cover_get_obj(ctx->cover, parent, COV_ATTR_INST);

   cover_obj_t inst = cover_inst_new(ctx->cover, tree_ident(block), parent_inst,
                                     block_name, lib_name(ctx->library),
                                     ctx->dotted);

   ctx->cscope = cover_scope_new(ctx->cover, inst, COVER_NULL_OBJ,
                                 CSCOPE_INSTANCE, tree_ident(block),
                                 *tree_loc(block));
}

static void elab_architecture(tree_t inst, tree_t arch, const elab_ctx_t *ctx)
{
   ident_t label = tree_ident(inst);
   ident_t ndotted = ident_prefix(ctx->dotted, label, '.');

   elab_ctx_t new_ctx = {
      .dotted = ndotted,
      .inst   = ctx->parent != NULL ? inst : NULL,
   };
   elab_inherit_context(&new_ctx, ctx);

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, label);
   tree_set_loc(b, tree_loc(inst));

   tree_add_stmt(ctx->out, b);
   new_ctx.out = b;

   new_ctx.library = lib_require(ident_until(tree_ident(arch), '.'));

   elab_cover_block(&new_ctx, arch);

   mod_cache_t *mc = elab_cached_module(tree_to_object(arch), &new_ctx);
   mc->count++;

   elab_instance_t *ei = ghash_get(mc->instances, inst);
   if (elab_can_clone_instance(ei, &new_ctx))
      new_ctx.cloned = tree_ident(ei->block);
   else {
      ei = pool_calloc(ctx->pool, sizeof(elab_instance_t));
      ei->block = vhdl_architecture_instance(arch, inst, new_ctx.dotted);
      ei->cscope = new_ctx.cscope;
      ei->first = b;

      elab_fold_generics(ei->block, &new_ctx);

      elab_context(arch);
      elab_context(tree_primary(arch));

      ghash_put(mc->instances, inst, ei);
      mc->unique++;
   }

   elab_push_scope(arch, &new_ctx);
   elab_generics(ei->block, inst, &new_ctx);
   elab_ports(ei->block, inst, &new_ctx);
   elab_decls(ei->block, &new_ctx);
   elab_vhdl_processes(ei->block, &new_ctx);

   if (elab_new_errors(&new_ctx) == 0) {
      vhdl_cover_block(b, new_ctx.cover, new_ctx.cscope);
      elab_lower(b, &new_ctx);
   }

   if (elab_new_errors(&new_ctx) == 0)
      elab_vhdl_sub_blocks(ei->block, &new_ctx);

   elab_pop_scope(&new_ctx);
}

static void elab_configuration(tree_t inst, tree_t unit, const elab_ctx_t *ctx)
{
   ident_t label = tree_ident(inst);
   ident_t ndotted = ident_prefix(ctx->dotted, label, '.');

   elab_ctx_t new_ctx = {
      .dotted = ndotted,
      .inst   = ctx->parent != NULL ? inst : NULL,
   };
   elab_inherit_context(&new_ctx, ctx);

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, label);
   tree_set_loc(b, tree_loc(inst));

   tree_add_stmt(ctx->out, b);
   new_ctx.out = b;

   new_ctx.library = lib_require(ident_until(tree_ident(unit), '.'));

   tree_t config = tree_decl(unit, 0);
   assert(tree_kind(config) == T_BLOCK_CONFIG);

   tree_t arch = tree_ref(config);
   assert(tree_kind(arch) == T_ARCH);

   elab_cover_block(&new_ctx, arch);

   mod_cache_t *mc = elab_cached_module(tree_to_object(unit), &new_ctx);
   mc->count++;

   elab_instance_t *ei = ghash_get(mc->instances, inst);
   if (elab_can_clone_instance(ei, &new_ctx))
      new_ctx.cloned = tree_ident(ei->block);
   else {
      ei = pool_calloc(ctx->pool, sizeof(elab_instance_t));
      ei->block = vhdl_config_instance(config, inst, new_ctx.dotted);
      ei->cscope = new_ctx.cscope;
      ei->first = b;

      elab_bind_components(ei->block, ei->block);
      elab_fold_generics(ei->block, &new_ctx);

      elab_context(arch);
      elab_context(tree_primary(arch));

      ghash_put(mc->instances, inst, ei);
      mc->unique++;
   }

   elab_push_scope(arch, &new_ctx);
   elab_generics(ei->block, inst, &new_ctx);
   elab_ports(ei->block, inst, &new_ctx);
   elab_decls(ei->block, &new_ctx);
   elab_vhdl_processes(ei->block, &new_ctx);

   if (error_count() == 0) {
      vhdl_cover_block(b, new_ctx.cover, new_ctx.cscope);
      elab_lower(b, &new_ctx);
      elab_vhdl_sub_blocks(ei->block, &new_ctx);
   }

   elab_pop_scope(&new_ctx);
}

static void elab_component(tree_t inst, tree_t comp, const elab_ctx_t *ctx)
{
   if (!tree_has_spec(inst)) {
      vlog_node_t mod = NULL;
      tree_t bind = elab_default_binding(inst, &mod, ctx);
      if (bind == NULL && mod != NULL) {
         elab_mixed_instance(inst, comp, mod, ctx);
         return;
      }

      tree_t spec = tree_new(T_SPEC);
      tree_set_loc(spec, tree_loc(inst));
      tree_set_ident(spec, tree_ident(inst));
      tree_set_value(spec, bind);

      tree_set_spec(inst, spec);
   }

   ident_t ndotted = ident_prefix(ctx->dotted, tree_ident(inst), '.');

   elab_ctx_t new_ctx = {
      .dotted = ndotted,
      .inst   = inst,
   };
   elab_inherit_context(&new_ctx, ctx);

   mod_cache_t *mc = elab_cached_module(tree_to_object(comp), &new_ctx);
   mc->count++;

   elab_instance_t *ei = ghash_get(mc->instances, inst);
   if (elab_can_clone_instance(ei, &new_ctx))
      new_ctx.cloned = tree_ident(ei->block);
   else {
      ei = pool_calloc(ctx->pool, sizeof(elab_instance_t));
      ei->block = vhdl_component_instance(comp, inst, ndotted);
      ei->cscope = new_ctx.cscope;

      elab_fold_generics(ei->block, ctx);

      ghash_put(mc->instances, inst, ei);
      mc->unique++;
   }

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, tree_ident(inst));
   tree_set_loc(b, tree_loc(inst));

   tree_add_stmt(ctx->out, b);
   new_ctx.out = b;

   elab_push_scope(comp, &new_ctx);
   elab_generics(ei->block, inst, &new_ctx);
   elab_ports(ei->block, inst, &new_ctx);

   if (elab_new_errors(&new_ctx) == 0) {
      elab_lower(b, &new_ctx);
      elab_vhdl_sub_blocks(ei->block, &new_ctx);
   }

   elab_pop_scope(&new_ctx);
}

static void elab_instance(tree_t t, const elab_ctx_t *ctx)
{
   if (ctx->depth == MAX_DEPTH) {
      diag_t *d = diag_new(DIAG_ERROR, tree_loc(t));
      diag_printf(d, "maximum instantiation depth of %d reached", MAX_DEPTH);
      diag_hint(d, NULL, "this is likely caused by unbounded recursion");
      diag_emit(d);
      return;
   }

   tree_t new = elab_override_instance_generics(t, ctx);
   new = elab_sdf_instance_generics(new, ctx);

   tree_t ref = tree_ref(t);
   switch (tree_kind(ref)) {
   case T_ENTITY:
      {
         tree_t arch = elab_deferred_arch(t, ref, ctx);
         if (arch == NULL)
            arch = elab_pick_arch(ref, NULL, tree_loc(new), ctx);

         elab_architecture(new, arch, ctx);
      }
      break;
   case T_ARCH:
      elab_architecture(new, ref, ctx);
      break;
   case T_COMPONENT:
      elab_component(new, ref, ctx);
      break;
   case T_CONFIGURATION:
      elab_configuration(new, ref, ctx);
      break;
   default:
      should_not_reach_here();
   }
}

static void elab_decls(tree_t t, const elab_ctx_t *ctx)
{
   const int ndecls = tree_decls(t);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(t, i);

      switch (tree_kind(d)) {
      case T_SIGNAL_DECL:
      case T_IMPLICIT_SIGNAL:
      case T_ALIAS:
      case T_FILE_DECL:
      case T_VAR_DECL:
      case T_CONST_DECL:
      case T_FUNC_BODY:
      case T_PROC_BODY:
      case T_FUNC_INST:
      case T_PROC_INST:
      case T_PROT_DECL:
      case T_PROT_BODY:
      case T_TYPE_DECL:
      case T_SUBTYPE_DECL:
      case T_PACK_BODY:
      case T_PACKAGE:
      case T_PACK_INST:
      case T_PSL_DECL:
      case T_ATTR_SPEC:
      case T_VERILOG:
         tree_add_decl(ctx->out, d);
         break;
      case T_FUNC_DECL:
      case T_PROC_DECL:
         if (!is_open_coded_builtin(tree_subkind(d)))
            tree_add_decl(ctx->out, d);
         break;
      default:
         break;
      }
   }
}

static void elab_push_scope(tree_t t, elab_ctx_t *ctx)
{
   tree_t h = tree_new(T_HIER);
   tree_set_loc(h, tree_loc(t));
   tree_set_subkind(h, tree_kind(t));
   tree_set_ref(h, t);

   tree_set_ident(h, ctx->dotted);
   tree_set_ident2(h, ctx->cloned ?: ctx->dotted);

   tree_add_decl(ctx->out, h);
}

static void elab_pop_scope(elab_ctx_t *ctx)
{
   if (ctx->lowered != NULL)
      unit_registry_finalise(ctx->registry, ctx->lowered);
}

static inline tree_t elab_eval_expr(tree_t t, const elab_ctx_t *ctx)
{
   void *context = *mptr_get(ctx->scope->privdata);
   return eval_must_fold(ctx->jit, t, ctx->registry, ctx->lowered, context);
}

static void elab_generate_range(tree_t r, int64_t *low, int64_t *high,
                                const elab_ctx_t *ctx)
{
   if (tree_subkind(r) == RANGE_EXPR) {
      tree_t value = tree_value(r);
      assert(tree_kind(value) == T_ATTR_REF);

      tree_t tmp = tree_new(T_ATTR_REF);
      tree_set_name(tmp, tree_name(value));
      tree_set_type(tmp, tree_type(r));
      tree_set_subkind(tmp, ATTR_LOW);

      tree_t tlow = elab_eval_expr(tmp, ctx);
      if (folded_int(tlow, low)) {
         tree_set_subkind(tmp, ATTR_HIGH);

         tree_t thigh = elab_eval_expr(tmp, ctx);
         if (folded_int(thigh, high))
            return;
      }

      error_at(tree_loc(r), "generate range is not static");
      *low = *high = 0;
   }
   else if (!folded_bounds(r, low, high)) {
      tree_t left  = elab_eval_expr(tree_left(r), ctx);
      tree_t right = elab_eval_expr(tree_right(r), ctx);

      int64_t ileft, iright;
      if (folded_int(left, &ileft) && folded_int(right, &iright)) {
         const bool asc = (tree_subkind(r) == RANGE_TO);
         *low = asc ? ileft : iright;
         *high = asc ? iright : ileft;
      }
      else {
         error_at(tree_loc(r), "generate range is not static");
         *low = *high = 0;
      }
   }
}

static bool elab_block_config_applies(tree_t config, int64_t index,
                                      const elab_ctx_t *ctx)
{
   if (tree_has_value(config)) {
      tree_t value = tree_value(config);

      int64_t ival;
      if (folded_int(value, &ival)
          || folded_int(elab_eval_expr(value, ctx), &ival))
         return ival == index;

      error_at(tree_loc(value), "index specification is not static");
      return false;
   }
   else if (tree_ranges(config) > 0) {
      int64_t low, high;
      elab_generate_range(tree_range(config, 0), &low, &high, ctx);
      return index >= low && index <= high;
   }
   else
      return true;
}

static tree_t elab_configure_generate(tree_t t, int64_t index,
                                      const elab_ctx_t *ctx)
{
   // LRM 93 section 1.3.1: apply the block configurations that were
   // saved by elab_defer_binding to one block of a generate statement

   tree_t copy = NULL, config = NULL;
   const int ndecls = tree_decls(t);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(t, i);
      if (tree_kind(d) != T_BLOCK_CONFIG)
         continue;

      if (copy == NULL)
         copy = vhdl_generate_copy(t);

      if (!elab_block_config_applies(d, index, ctx))
         continue;

      if (config != NULL) {
         diag_t *diag = diag_new(DIAG_ERROR, tree_loc(d));
         diag_printf(diag, "block %s(%"PRIi64") is configured more than once",
                     istr(tree_ident(t)), index);
         diag_hint(diag, tree_loc(config), "previous configuration");
         diag_hint(diag, tree_loc(d), "configured again here");
         diag_emit(diag);
         break;
      }

      config = d;
   }

   if (config != NULL)
      elab_bind_components(copy, config);

   return copy ?: t;
}

static void elab_for_generate(tree_t template, const elab_ctx_t *ctx)
{
   int64_t low, high;
   elab_generate_range(tree_range(template, 0), &low, &high, ctx);

   ident_t label = tree_ident(template), first = NULL;

   for (int64_t i = low; i <= high; i++) {
      ident_t id = ident_sprintf("%s(%"PRIi64")", istr(label), i);
      ident_t ndotted = ident_prefix(ctx->dotted, id, '.');

      tree_t t = elab_configure_generate(template, i, ctx);

      tree_t b = tree_new(T_BLOCK);
      tree_set_ident(b, id);
      tree_set_loc(b, tree_loc(t));

      tree_add_stmt(ctx->out, b);

      tree_t g = tree_decl(t, 0);
      assert(tree_kind(g) == T_GENERIC_DECL);

      tree_t map = tree_new(T_PARAM);
      tree_set_subkind(map, P_POS);
      tree_set_loc(map, tree_loc(g));
      tree_set_value(map, get_int_lit(g, NULL, i));

      tree_add_generic(b, g);
      tree_add_genmap(b, map);

      elab_ctx_t new_ctx = {
         .out     = b,
         .dotted  = ndotted,
      };
      elab_inherit_context(&new_ctx, ctx);

      if (t != template)
         ;   // The blocks can have different bindings
      else if (i == low)
         first = ndotted;
      else
         new_ctx.cloned = first;

      elab_cover_block(&new_ctx, t);
      elab_push_scope(t, &new_ctx);

      if (elab_new_errors(&new_ctx) == 0) {
         elab_decls(t, &new_ctx);
         elab_vhdl_processes(t, &new_ctx);
      }

      if (elab_new_errors(&new_ctx) == 0) {
         vhdl_cover_block(b, new_ctx.cover, new_ctx.cscope);
         elab_lower(b, &new_ctx);
         elab_vhdl_sub_blocks(t, &new_ctx);
      }

      elab_pop_scope(&new_ctx);
   }
}

static bool elab_generate_test(tree_t value, const elab_ctx_t *ctx)
{
   bool test;
   if (folded_bool(value, &test))
      return test;

   tree_t folded = elab_eval_expr(value, ctx);

   if (folded_bool(folded, &test))
      return test;

   error_at(tree_loc(value), "generate expression is not static");
   return false;
}

static void elab_if_generate(tree_t t, const elab_ctx_t *ctx)
{
   const int nconds = tree_conds(t);
   for (int i = 0; i < nconds; i++) {
      tree_t cond = tree_cond(t, i);
      if (!tree_has_value(cond) || elab_generate_test(tree_value(cond), ctx)) {
         tree_t b = tree_new(T_BLOCK);
         tree_set_loc(b, tree_loc(cond));
         tree_set_ident(b, tree_ident(cond));

         tree_add_stmt(ctx->out, b);

         ident_t name = tree_ident(cond);
         ident_t ndotted = ident_prefix(ctx->dotted, name, '.');

         elab_ctx_t new_ctx = {
            .out    = b,
            .dotted = ndotted,
         };
         elab_inherit_context(&new_ctx, ctx);

         elab_cover_block(&new_ctx, t);
         elab_push_scope(t, &new_ctx);
         elab_decls(cond, &new_ctx);
         elab_vhdl_processes(cond, &new_ctx);

         if (error_count() == 0) {
            vhdl_cover_block(b, new_ctx.cover, new_ctx.cscope);
            elab_lower(b, &new_ctx);
            elab_vhdl_sub_blocks(cond, &new_ctx);
         }

         elab_pop_scope(&new_ctx);
         return;
      }
   }
}

static void elab_case_generate(tree_t t, const elab_ctx_t *ctx)
{
   void *context = *mptr_get(ctx->scope->privdata);
   const int nerrors = error_count();
   tree_t chosen = eval_case(ctx->jit, t, ctx->lowered, context);
   if (chosen == NULL) {
      if (error_count() == nerrors)
         error_at(tree_loc(t), "no choice of case generate statement %pI "
                  "covers the value of its expression",
                  tree_ident(t));
      return;
   }

   ident_t id = tree_has_ident(chosen) ? tree_ident(chosen) : tree_ident(t);

   tree_t b = tree_new(T_BLOCK);
   tree_set_loc(b, tree_loc(chosen));
   tree_set_ident(b, id);

   tree_add_stmt(ctx->out, b);

   ident_t ndotted = ident_prefix(ctx->dotted, id, '.');

   elab_ctx_t new_ctx = {
      .out    = b,
      .dotted = ndotted,
   };
   elab_inherit_context(&new_ctx, ctx);

   elab_cover_block(&new_ctx, t);
   elab_push_scope(t, &new_ctx);
   elab_decls(chosen, &new_ctx);
   elab_vhdl_processes(chosen, &new_ctx);

   if (error_count() == 0) {
      vhdl_cover_block(b, new_ctx.cover, new_ctx.cscope);
      elab_lower(b, &new_ctx);
      elab_vhdl_sub_blocks(chosen, &new_ctx);
   }

   elab_pop_scope(&new_ctx);
}

static void elab_vhdl_processes(tree_t t, const elab_ctx_t *ctx)
{
   const int nstmts = tree_stmts(t);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(t, i);

      switch (tree_kind(s)) {
      case T_PROCESS:
      case T_PSL_DIRECT:
         tree_add_stmt(ctx->out, s);
         break;
      default:
         break;
      }
   }
}

static void elab_vhdl_sub_blocks(tree_t t, const elab_ctx_t *ctx)
{
   const int nstmts = tree_stmts(t);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(t, i);

      switch (tree_kind(s)) {
      case T_INSTANCE:
         elab_instance(s, ctx);
         break;
      case T_BLOCK:
         elab_vhdl_block(s, ctx);
         break;
      case T_FOR_GENERATE:
         elab_for_generate(s, ctx);
         break;
      case T_IF_GENERATE:
         elab_if_generate(s, ctx);
         break;
      case T_CASE_GENERATE:
         elab_case_generate(s, ctx);
         break;
      case T_PROCESS:
      case T_PSL_DIRECT:
         break;
      default:
         fatal_trace("unexpected statement %s", tree_kind_str(tree_kind(s)));
      }
   }
}

static void elab_vhdl_block(tree_t t, const elab_ctx_t *ctx)
{
   ident_t id = tree_ident(t);

   tree_t b = tree_new(T_BLOCK);
   tree_set_ident(b, id);
   tree_set_loc(b, tree_loc(t));

   tree_add_stmt(ctx->out, b);

   ident_t ndotted = ident_prefix(ctx->dotted, id, '.');

   elab_ctx_t new_ctx = {
      .out    = b,
      .dotted = ndotted,
   };
   elab_inherit_context(&new_ctx, ctx);

   elab_cover_block(&new_ctx, t);
   elab_push_scope(t, &new_ctx);
   elab_generics(t, t, &new_ctx);
   elab_ports(t, t, &new_ctx);
   elab_decls(t, &new_ctx);
   elab_vhdl_processes(t, &new_ctx);

   if (elab_new_errors(&new_ctx) == 0) {
      vhdl_cover_block(b, new_ctx.cover, new_ctx.cscope);
      elab_lower(b, &new_ctx);
      elab_vhdl_sub_blocks(t, &new_ctx);
   }

   elab_pop_scope(&new_ctx);
}

static tree_t elab_top_level_binding(tree_t arch, const elab_ctx_t *ctx)
{
   tree_t inst = tree_new(T_INSTANCE);
   tree_set_ident(inst, ident_rfrom(tree_ident(tree_primary(arch)), '.'));
   tree_set_loc(inst, tree_loc(arch));
   tree_set_ref(inst, arch);
   tree_set_class(inst, C_ARCHITECTURE);

   tree_t entity = tree_primary(arch);
   const int ngenerics = tree_generics(entity);

   for (int i = 0; i < ngenerics; i++) {
      tree_t g = tree_generic(entity, i);
      ident_t name = tree_ident(g);
      tree_flags_t flags = tree_flags(g);

      if (flags & TREE_F_PREDEFINED)
         continue;    // Predefined generic subprograms
      else if (tree_class(g) != C_CONSTANT) {
         error_at(tree_loc(g), "only constant top-level generics are "
                  "supported");
         continue;
      }

      tree_t value = elab_find_generic_override(g, ctx);

      if (value == NULL && (flags & TREE_F_VITAL))
         value = vital_override_generic(g);

      if (value == NULL && tree_has_value(g))
         value = tree_value(g);

      if (value == NULL) {
         error_at(tree_loc(g), "generic %pI of top-level entity must have "
                  "default value or be specified using -gNAME=VALUE", name);
         continue;
      }

      tree_t map = tree_new(T_PARAM);
      tree_set_subkind(map, P_POS);
      tree_set_pos(map, i);
      tree_set_value(map, value);

      tree_add_genmap(inst, map);
   }

   const int nports = tree_ports(entity);
   for (int i = 0; i < nports; i++) {
      tree_t p = tree_port(entity, i);

      tree_t m = tree_new(T_PARAM);
      tree_set_subkind(m, P_POS);
      tree_set_pos(m, i);

      if (tree_class(p) == C_VARIABLE) {
         diag_t *d = diag_new(DIAG_ERROR, tree_loc(p));
         diag_printf(d, "top-level port %pI with variable class cannot be "
                     "unconnected", tree_ident(p));
         diag_lrm(d, STD_19, "6.5.6.3");
         diag_emit(d);
      }
      else if (tree_subkind(p) == PORT_IN && tree_has_value(p))
         tree_set_value(m, tree_value(p));
      else {
         type_t type = tree_type(p);
         if (type_is_unconstrained(type))
            error_at(tree_loc(p), "unconnected top-level port %pI cannot have "
                     "unconstrained type %pT", tree_ident(p), type);

         tree_t open = tree_new(T_OPEN);
         tree_set_type(open, type);
         tree_set_loc(open, tree_loc(p));

         tree_set_value(m, open);
      }

      tree_add_param(inst, m);
   }

   return inst;
}

static void elab_add_generic(const char *name, const char *value, bool soft)
{
   ident_t id = ident_new(name);

   for (generic_list_t *it = generic_override; it != NULL; it = it->next) {
      if (it->name == id && it->soft == soft)
         fatal("generic %s already has value '%s'", name, it->value);
   }

   generic_list_t *new = xcalloc(sizeof(generic_list_t));
   new->name    = id;
   new->value   = xstrdup(value);
   new->pattern = (strchr(name, '*') != NULL);
   new->soft    = soft;
   new->next    = generic_override;

   generic_override = new;
}

void elab_set_generic(const char *name, const char *value)
{
   elab_add_generic(name, value, false);
}

void elab_set_generic_default(const char *name, const char *value)
{
   elab_add_generic(name, value, true);
}

static void elab_vhdl_root(tree_t t, const elab_ctx_t *ctx)
{
   tree_t arch = t;
   switch (tree_kind(t)) {
   case T_ENTITY:
      arch = elab_pick_arch(t, NULL, tree_loc(t), ctx);
      // Fall-through
   case T_ARCH:
      {
         tree_t bind = elab_top_level_binding(arch, ctx);

         if (error_count() == 0)
            elab_architecture(bind, arch, ctx);
      }
      break;
   case T_CONFIGURATION:
      {
         tree_t config = tree_decl(t, 0);
         assert(tree_kind(config) == T_BLOCK_CONFIG);

         tree_t inst = elab_top_level_binding(tree_ref(config), ctx);

         if (error_count() == 0)
            elab_configuration(inst, t, ctx);
      }
      break;
   default:
      fatal("%pI is not a suitable top-level unit", tree_ident(t));
   }
}

static void elab_verilog_root(vlog_node_t v, const elab_ctx_t *ctx)
{
   if (vlog_kind(v) == V_PACKAGE)
      fatal("%pI is not a suitable top-level unit", vlog_ident(v));

    ident_t label = vlog_ident2(v);

   vlog_node_t stmt = vlog_new(V_MOD_INST);
   vlog_set_ident(stmt, label);

   vlog_node_t list = vlog_new(V_INST_LIST);
   vlog_set_ident(list, label);
   vlog_add_stmt(list, stmt);
   vlog_set_loc(list, vlog_loc(v));

   elab_verilog_module(NULL, label, v, list, stmt, 0, ctx);
}

static void elab_bind_hier_call(vlog_node_t v)
{
   // The hierarchical name of the task or function was resolved by
   // elab_rewrite_hier_ref_cb: check the arguments and fill in default
   // values
   vlog_node_t href = vlog_value(v);
   if (!vlog_has_ref(href))
      return;   // Error reported earlier

   vlog_node_t decl = vlog_ref(href);

   const bool is_func = vlog_kind(v) == V_USER_FCALL;
   if (!is_func && vlog_kind(decl) == V_FUNC_DECL && !vlog_has_type(decl))
      ;   // Void function called as a statement
   else if (vlog_kind(decl) != (is_func ? V_FUNC_DECL : V_TASK_DECL)
            || (is_func && !vlog_has_type(decl))) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "%pQ is not a %s", vlog_ident(decl),
                  is_func ? "function" : "task");
      diag_hint(d, vlog_loc(decl), "%pQ declared here", vlog_ident(decl));
      diag_emit(d);
      return;
   }

   if (!vlog_order_named_args(v, decl))
      return;

   const int nparams = vlog_params(v);
   const int nports = vlog_ports(decl);

   for (int i = 0; i < nports; i++) {
      vlog_node_t port = vlog_port(decl, i);
      if (i < nparams && vlog_kind(vlog_param(v, i)) != V_EMPTY)
         continue;
      else if (!vlog_has_value(port)) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
         diag_printf(d, "missing %pQ argument %pQ without a default value",
                     vlog_ident(decl), vlog_ident(port));
         diag_hint(d, vlog_loc(port), "%pQ declared here", vlog_ident(port));
         diag_emit(d);
         return;
      }
      else if (i < nparams)
         vlog_set_param(v, i, vlog_value(port));
      else
         vlog_add_param(v, vlog_value(port));
   }

   if (nparams > nports) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "expected at most %d argument%s for %pQ but have %d",
                  nports, nports != 1 ? "s" : "", vlog_ident(decl), nparams);
      diag_hint(d, vlog_loc(decl), "%pQ declared here", vlog_ident(decl));
      diag_emit(d);
      return;
   }

   vlog_set_ref(v, decl);
}

static vlog_node_t elab_find_decl(tree_t b, ident_t id)
{
   const int ndecls = tree_decls(b);
   for (int i = 0; i < ndecls; i++) {
      tree_t wrap = tree_decl(b, i);
      if (tree_kind(wrap) != T_VERILOG)
         continue;

      vlog_node_t vd = tree_vlog(wrap);
      if (vlog_kind(vd) != V_PORT_MAP && vlog_ident(vd) == id)
         return vd;
   }

   return NULL;
}

static vlog_node_t elab_find_member(vlog_node_t v)
{
   vlog_node_t type = vlog_get_type(vlog_value(v));
   if (type == NULL)
      return NULL;

   switch (vlog_kind(type)) {
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const int ndecls = vlog_decls(type);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(type, i);
            if (vlog_ident(d) == vlog_ident(v))
               return d;
         }
      }
      return NULL;
   default:
      return NULL;
   }
}

static vlog_node_t elab_virtual_member(vlog_node_t v)
{
   // The prefix is a virtual interface in another instance

   vlog_node_t type = vlog_get_type(vlog_value(v));
   if (!vlog_is_virtual_type(type) || !vlog_has_ref(type))
      return NULL;

   vlog_node_t modport = NULL, entry = NULL;
   if (vlog_has_ident2(type))
      entry = vlog_modport_entry(type, vlog_ident(v), &modport);

   if (modport != NULL
       && (entry == NULL || (vlog_kind(entry) == V_PORT_DECL
                             && vlog_has_value(entry)))) {
      error_at(vlog_loc(v), "sorry, %pQ cannot be used here with modport %pQ "
               "of a virtual interface in another instance", vlog_ident(v),
               vlog_ident(modport));
      return v;
   }

   vlog_node_t d = vlog_virtual_member(type, vlog_ident(v));
   if (d == NULL) {
      error_at(vlog_loc(v), "interface %pQ has no member named %pQ",
               vlog_ident2(vlog_ref(type)), vlog_ident(v));
      return v;
   }

   if (vlog_kind(d) == V_LOCALPARAM) {
      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_loc(ref, vlog_loc(v));
      vlog_set_ident(ref, vlog_ident(d));
      vlog_set_ref(ref, d);
      return ref;
   }

   vlog_node_t h = vlog_new(V_HIER_REF);
   vlog_set_loc(h, vlog_loc(v));
   vlog_set_ident(h, vlog_ident(d));
   vlog_set_value(h, vlog_value(v));
   vlog_set_ref(h, d);
   return h;
}

static vlog_node_t elab_array_size(vlog_node_t v)
{
   // The name A.B.size is the number of elements if A.B is a dynamic array

   vlog_node_t value = vlog_value(v);
   const vlog_shape_t shape = vlog_shape_of(value);
   if (!vlog_shape_dynamic(shape))
      return NULL;

   ident_t id = vlog_ident(v);
   if (id != ident_new("size")
       && !(id == ident_new("num") && vlog_assoc_dim(value) != NULL)) {
      error_at(vlog_loc(v), "sorry, method %pQ of an array in another instance "
               "is not supported", id);
      return NULL;
   }

   vlog_node_t size = vlog_new(V_SYS_FCALL);
   vlog_set_ident(size, ident_new("$size"));
   vlog_set_subkind(size, V_SYSTF_SIZE);
   vlog_add_param(size, value);
   vlog_set_loc(size, vlog_loc(v));
   return size;
}

static vlog_node_t elab_modport_name_cb(vlog_node_t v, void *arg)
{
   // Names in the expression of a modport are relative to the interface

   modport_name_t *mn = arg;

   if (vlog_kind(v) != V_REF || !vlog_has_ref(v))
      return v;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) == V_PORT_DECL && vlog_has_ref(d))
      d = vlog_ref(d);

   switch (vlog_kind(d)) {
   case V_NET_DECL:
   case V_VAR_DECL:
      {
         vlog_node_t h = vlog_new(V_HIER_REF);
         vlog_set_loc(h, vlog_loc(v));
         vlog_set_ident(h, vlog_ident(v));
         vlog_set_value(h, mn->prefix);
         vlog_set_ref(h, d);
         hset_insert(mn->bound, h);
         return h;
      }
   default:
      return v;
   }
}

static vlog_node_t elab_modport_entry(vlog_node_t port, tree_t b, ident_t id,
                                      vlog_node_t *modport)
{
   // The item with this name in the modport of an interface port

   *modport = NULL;

   if (port == NULL || !vlog_has_value(port))
      return NULL;

   vlog_node_t body = vlog_block_body(b);
   if (body != NULL)
      *modport = elab_find_modport(body, vlog_ident(vlog_value(port)));

   if (*modport == NULL)
      return NULL;

   const int nparams = vlog_params(*modport);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(*modport, i);
      if (vlog_ident(p) == id)
         return p;
   }

   return NULL;
}

static vlog_node_t elab_split_hier_ref(vlog_node_t v)
{
   // The last part of the path was not found so it may be a variable with
   // a structure type: change the name A.B.C where B is not an instance to
   // a selection of the member C from the object A.B

   vlog_node_t prefix = vlog_value(v);
   if (!vlog_has_value(prefix))
      return NULL;

   vlog_node_t h = vlog_new(V_HIER_REF);
   vlog_set_loc(h, vlog_loc(prefix));
   vlog_set_ident(h, vlog_ident(prefix));
   vlog_set_value(h, vlog_value(prefix));

   vlog_node_t value = h;
   if (vlog_params(prefix) > 0) {
      value = vlog_new(V_BIT_SELECT);
      vlog_set_loc(value, vlog_loc(prefix));
      vlog_set_value(value, h);
      vlog_add_param(value, vlog_param(prefix, 0));
   }

   vlog_node_t m = vlog_new(V_MEMBER_REF);
   vlog_set_loc(m, vlog_loc(v));
   vlog_set_ident(m, vlog_ident(v));
   vlog_set_value(m, value);
   return m;
}

static vlog_node_t elab_find_subroutine(vlog_node_t scope, ident_t name)
{
   const int ndecls = vlog_decls(scope);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(scope, i);
      switch (vlog_kind(d)) {
      case V_FUNC_DECL:
      case V_TASK_DECL:
         if (vlog_ident(d) == name)
            return d;
         break;
      case V_IMPORT_DECL:
         if (vlog_has_ref(d)
             && (!vlog_has_ident(d) || vlog_ident(d) == name)) {
            vlog_node_t s = elab_find_subroutine(vlog_ref(d), name);
            if (s != NULL)
               return s;
         }
         break;
      default:
         break;
      }
   }

   return NULL;
}

static vlog_node_t elab_unit_call_cb(vlog_node_t v, void *arg)
{
   const elab_ctx_t *ctx = arg;

   switch (vlog_kind(v)) {
   case V_USER_FCALL:
   case V_USER_TCALL:
      break;
   default:
      return v;
   }

   if (vlog_has_ref(v) || !vlog_has_value(v))
      return v;

   vlog_node_t href = vlog_value(v);
   if (vlog_kind(href) != V_HIER_REF || vlog_has_ref(href)
       || !vlog_is_upward_call(vlog_value(href)))
      return v;

   // The name of the unit is chosen by the parser
   char hash[SHA_HEX_LEN];
   get_hex_hash(loc_file_str(vlog_loc(ctx->module)) ?: "", hash);

   vlog_node_t d = NULL;
   for (int i = 1; d == NULL; i++) {
      ident_t name = ident_sprintf("%s.%s$%d", istr(lib_name(ctx->library)),
                                   hash, i);
      object_t *obj = lib_get_generic(ctx->library, name, NULL);
      if (obj == NULL)
         return v;

      vlog_node_t unit = vlog_from_object(obj);
      if (unit != NULL && vlog_kind(unit) == V_NAMESPACE)
         d = elab_find_subroutine(unit, vlog_ident(href));
   }

   vlog_node_t call = vlog_new(vlog_kind(v));
   vlog_set_ident(call, vlog_ident(d));
   vlog_set_loc(call, vlog_loc(v));
   vlog_set_value(call, href);

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      vlog_add_param(call, vlog_param(v, i));

   vlog_set_ref(href, d);
   elab_bind_hier_call(call);
   vlog_set_value(call, NULL);

   if (vlog_has_ref(call))
      elab_verilog_package(vlog_package_of(d), ctx);

   return call;
}

static void elab_unit_calls(vlog_node_t body, const elab_ctx_t *ctx)
{
   // A subroutine in the compilation unit scope may be declared after the
   // module which calls it and hides one in an enclosing instance, see
   // 1800-2023 section 23.8.1

   vlog_rewrite(body, NULL, elab_unit_call_cb, (void *)ctx);
}

static tree_t elab_first_scope(vlog_node_t prefix, const elab_rewrite_t *rw)
{
   // Search upwards from the scope containing the reference for the
   // first component of the name

   while (vlog_has_value(prefix))
      prefix = vlog_value(prefix);

   if (rw->ctx != NULL) {
      if (elab_mod_ref_name(prefix) == NULL)
         return NULL;

      for (const elab_ctx_t *it = rw->ctx; it != NULL; it = it->parent) {
         if (it->out != NULL && tree_kind(it->out) == T_BLOCK
             && vlog_scope_has_mod_ref(prefix, it->out))
            return it->out;
      }

      return NULL;
   }

   for (rt_scope_t *s = rw->scope; s != NULL; s = s->parent) {
      if (s->where != NULL && tree_kind(s->where) == T_BLOCK
          && vlog_scope_has_mod_ref(prefix, s->where))
         return s->where;
   }

   return rw->scope->where;
}

static bool elab_is_block_path(vlog_node_t prefix, tree_t where)
{
   // True if every part of the path is the name of a block

   ident_t id = elab_mod_ref_name(prefix);
   if (id == NULL)
      return false;

   if (vlog_has_value(prefix)) {
      vlog_node_t up = vlog_value(prefix);
      if (!elab_is_block_path(up, where))
         return false;

      where = vlog_walk_mod_refs(up, where);
      return vlog_find_block(where, id) != NULL;
   }
   else if (vlog_is_upward_call(prefix))
      return true;   // Any error is reported later
   else if (vlog_find_first_block(where, prefix) != NULL)
      return true;

   // Name of a top-level instance
   return vlog_find_first_block(tree_container(where), prefix) != NULL;
}

static void elab_proc_scope_cb(vlog_node_t v, void *arg)
{
   node_list_t *list = arg;

   switch (vlog_kind(v)) {
   case V_SEQ_BLOCK:
   case V_FORK:
   case V_GEN_BLOCK:
      if (vlog_has_ident(v))
         APUSH(*list, v);
      break;
   case V_TASK_DECL:
   case V_FUNC_DECL:
      APUSH(*list, v);
      break;
   default:
      break;
   }
}

static void elab_contains_cb(vlog_node_t v, void *arg)
{
   vlog_node_t *find = arg;
   if (*find == v)
      *find = NULL;
}

static vlog_node_t elab_find_proc_scope(vlog_node_t parent, ident_t id)
{
   // Find the named block or subroutine which is directly inside PARENT

   node_list_t all = AINIT;
   vlog_visit(parent, elab_proc_scope_cb, &all);

   vlog_node_t result = NULL;
   for (int i = 0; i < all.count && result == NULL; i++) {
      vlog_node_t v = all.items[i];
      if (v == parent || vlog_ident(v) != id || vlog_kind(v) == V_GEN_BLOCK)
         continue;

      // The blocks around this one follow it in the list
      bool inner = false;
      for (int j = i + 1; j < all.count && !inner; j++) {
         if (all.items[j] != parent) {
            vlog_node_t find = v;
            vlog_visit(all.items[j], elab_contains_cb, &find);
            inner = find == NULL;
         }
      }

      if (!inner)
         result = v;
   }

   ACLEAR(all);
   return result;
}

static vlog_node_t elab_walk_proc_scopes(vlog_node_t prefix, tree_t where,
                                         tree_t *block, vlog_node_t *path)
{
   // Find the named block or subroutine for a hierarchical name. BLOCK is
   // the instance which contains this and PATH its name.

   vlog_node_t parent = NULL;
   *block = where;
   *path = NULL;

   if (vlog_has_value(prefix)) {
      vlog_node_t up = vlog_value(prefix);
      if (elab_is_block_path(up, where)) {
         *block = vlog_walk_mod_refs(up, where);
         *path = up;
      }
      else if ((parent = elab_walk_proc_scopes(up, where, block, path)) == NULL)
         return NULL;
   }

   if (parent == NULL && (*block == NULL
                          || (parent = vlog_block_body(*block)) == NULL))
      return NULL;
   else if (vlog_params(prefix) > 0)
      return NULL;

   return elab_find_proc_scope(parent, vlog_ident(prefix));
}

static vlog_node_t elab_find_static(vlog_node_t v, const elab_rewrite_t *rw)
{
   // Replace the name of a static variable in a named block or a subroutine
   // by the name of the variable in the module: see 1800-2023 section 23.6

   ident_t id = vlog_ident(v);
   const size_t len = ident_len(id);

   for (rt_scope_t *s = rw->scope; s != NULL; s = s->parent) {
      if (s->where == NULL || tree_kind(s->where) != T_BLOCK)
         continue;

      tree_t b;
      vlog_node_t path, p =
         elab_walk_proc_scopes(vlog_value(v), s->where, &b, &path);
      if (p == NULL)
         continue;

      const int ndecls = vlog_decls(p);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(p, i);
         const vlog_kind_t kind = vlog_kind(d);

         ident_t name = vlog_ident(d);
         if (name == id && kind == V_LOCALPARAM) {
            vlog_node_t ref = vlog_new(V_REF);
            vlog_set_loc(ref, vlog_loc(v));
            vlog_set_ident(ref, id);
            vlog_set_ref(ref, d);
            return ref;
         }
         else if (name == id && kind == V_LOCAL_DECL) {
            if (vlog_flags(d) & VLOG_F_AUTOMATIC)
               error_at(vlog_loc(v), "automatic variable %pQ cannot be "
                        "referenced by a hierarchical name", id);
            else
               error_at(vlog_loc(v), "sorry, cannot reference %pQ in %pQ by a "
                        "hierarchical name", id, vlog_ident(p));
            return v;
         }
         else if (kind != V_VAR_DECL || ident_len(name) <= len
                  || !ident_starts_with(name, id)
                  || ident_char(name, len) != '#')
            continue;

         if (path == NULL) {
            // Declared in this instance or one of those above it
            path = vlog_new(V_MOD_REF);
            vlog_set_loc(path, vlog_loc(v));
            vlog_set_ident(path, vlog_ident2(vlog_block_body(b)));
         }

         vlog_node_t h = vlog_new(V_HIER_REF);
         vlog_set_loc(h, vlog_loc(v));
         vlog_set_ident(h, name);
         vlog_set_value(h, path);
         vlog_set_ref(h, d);
         return h;
      }

      return NULL;
   }

   return NULL;
}

static vlog_node_t elab_find_enum_name(vlog_node_t body, ident_t id)
{
   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      switch (vlog_kind(d)) {
      case V_TYPE_DECL:
      case V_VAR_DECL:
      case V_NET_DECL:
         {
            vlog_node_t type = vlog_type(d);
            if (vlog_kind(type) != V_ENUM_DECL)
               break;

            const int nnames = vlog_decls(type);
            for (int j = 0; j < nnames; j++) {
               vlog_node_t name = vlog_decl(type, j);
               if (vlog_ident(name) == id)
                  return name;
            }
         }
         break;
      default:
         break;
      }
   }

   return NULL;
}

static vlog_node_t elab_fold_index_cb(vlog_node_t v, void *arg)
{
   // The index of a generate block or of an instance in an array may be
   // an expression of genvars and parameters such as "g[i - 1]"

   const elab_ctx_t *ctx = arg;

   if (vlog_kind(v) != V_MOD_REF)
      return v;

   int64_t index[3];   // The last one marks an indexed range
   bool constant = true;
   const int nparams = vlog_params(v);
   assert(nparams <= ARRAY_LEN(index));

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_get_const(p, &(index[i])))
         continue;
      else if (!vlog_fold_value(p, ctx->mir, ctx->jit, &(index[i])))
         return v;   // Error is reported later

      constant = false;
   }

   if (constant)
      return v;

   vlog_node_t new = vlog_new(V_MOD_REF);
   vlog_set_loc(new, vlog_loc(v));
   vlog_set_ident(new, vlog_ident(v));

   for (int i = 0; i < nparams; i++) {
      vlog_node_t num = vlog_new(V_NUMBER);
      vlog_set_loc(num, vlog_loc(vlog_param(v, i)));
      vlog_set_number(num, number_from_int(index[i]));
      vlog_add_param(new, num);
   }

   if (vlog_has_value(v))
      vlog_set_value(new, vlog_value(v));

   return new;
}

static bool elab_is_interface_name(vlog_node_t v, const elab_rewrite_t *rw)
{
   // True if the last part of the name is an instance and not an object in
   // one

   vlog_node_t prefix = vlog_value(v);
   tree_t where = elab_first_scope(prefix, rw);
   if (where == NULL || !elab_is_block_path(prefix, where))
      return false;

   tree_t b = vlog_walk_mod_refs(prefix, where);
   return b != NULL && elab_find_decl(b, vlog_ident(v)) == NULL;
}

static void elab_bind_instance_value(vlog_node_t v, const elab_rewrite_t *rw)
{
   // The name of an instance is assigned to a virtual interface

   vlog_node_t type = vlog_type(vlog_ref(v)), mr;
   if (vlog_is_instance_value(v))
      mr = vlog_value(v);
   else {
      mr = vlog_new(V_MOD_REF);
      vlog_set_loc(mr, vlog_loc(v));
      vlog_set_ident(mr, vlog_ident(v));
      vlog_set_value(mr, vlog_value(v));
   }

   tree_t where = elab_first_scope(mr, rw), b = NULL;
   if (where != NULL)
      b = vlog_walk_mod_refs(mr, where);

   if (b == NULL) {
      if (where == NULL)
         error_at(vlog_loc(v), "instance %pQ not found", vlog_ident(mr));
      return;
   }

   vlog_node_t body = vlog_block_body(b);
   if (body == NULL || !vlog_is_interface(body)) {
      error_at(vlog_loc(v), "%pQ is not an instance of an interface",
               vlog_ident(mr));
      return;
   }
   else if (vlog_has_ref(type)) {
      vlog_node_t iface = vlog_ref(type), param = NULL;
      if (vlog_ident2(iface) != vlog_ident2(body)) {
         error_at(vlog_loc(v), "instance %pQ of interface %pQ is not "
                  "compatible with virtual interface %pQ", vlog_ident(mr),
                  vlog_ident2(body), vlog_ident2(iface));
         return;
      }
      else if (!vlog_same_interface(type, body, &param)) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
         diag_printf(d, "instance %pQ is not compatible with the virtual "
                     "interface as parameter %pQ of interface %pQ has another "
                     "value", vlog_ident(mr), vlog_ident(param),
                     vlog_ident2(iface));
         diag_hint(d, vlog_loc(type), "type of the virtual interface");
         diag_emit(d);
         return;
      }

      vlog_node_t scope = vlog_virtual_scope(type);
      const int ndecls = vlog_decls(scope);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(scope, i);
         if (!vlog_has_ident(d))
            continue;   // Import of a package

         ident_t id = vlog_ident(d);
         const int slot = vlog_virtual_slot(scope, id);
         if (slot >= 0 && vlog_virtual_slot(body, id) != slot) {
            error_at(vlog_loc(v), "sorry, the declarations in instance %pQ are "
                     "different from those in the virtual interface",
                     vlog_ident(mr));
            return;
         }
      }
   }

   vlog_set_ident(v, vlog_instance_value_name());
   vlog_set_value(v, mr);
}

static void elab_bind_handle(vlog_node_t v, const elab_rewrite_t *rw)
{
   // Assignment of the name of an instance to a virtual interface in another
   // instance: the type was not known before

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) != V_HIER_REF || vlog_has_ref(value))
      return;

   vlog_node_t type = vlog_get_type(vlog_target(v));
   if (!vlog_is_virtual_type(type) || !elab_is_interface_name(value, rw))
      return;

   vlog_node_t d = vlog_new(V_VAR_DECL);
   vlog_set_loc(d, vlog_loc(value));
   vlog_set_ident(d, vlog_instance_value_name());
   vlog_set_type(d, type);
   vlog_set_flags(d, VLOG_F_CONST);

   vlog_set_ref(value, d);
   elab_bind_instance_value(value, rw);
}

static vlog_node_t elab_struct_type(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_USER_FCALL:
      {
         vlog_node_t type = vlog_get_type(v);
         if (type != NULL && vlog_kind(type) == V_STRUCT_DECL
             && !(vlog_flags(type) & VLOG_F_PACKED))
            return type;
      }
      // Fall-through
   default:
      return NULL;
   }
}

static void elab_check_struct_types(vlog_node_t v)
{
   // The size of a structure declared in an interface was not known before

   vlog_node_t target = vlog_target(v), value = vlog_value(v);
   if (vlog_kind(target) != V_HIER_REF && vlog_kind(value) != V_HIER_REF)
      return;

   vlog_node_t ltype = elab_struct_type(target);
   vlog_node_t rtype = elab_struct_type(value);
   if (ltype == NULL || rtype == NULL || vlog_same_declaration(ltype, rtype))
      return;

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(value));
   diag_printf(d, "value is not compatible with the target as the members of "
               "the structures have different sizes");
   diag_hint(d, vlog_loc(rtype), "type of the value");
   diag_hint(d, vlog_loc(value), "in this assignment");
   diag_emit(d);
}

static vlog_node_t elab_rewrite_hier_ref_cb(vlog_node_t v, void *arg)
{
   const elab_rewrite_t *rw = arg;
   const bool early = rw->ctx != NULL;
   vlog_node_t vtype = NULL;

   switch (vlog_kind(v)) {
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (vlog_kind(v) == V_USER_FCALL && vlog_has_value(v)
          && vlog_kind(vlog_value(v)) == V_SYS_FCALL && vlog_params(v) == 0)
         return vlog_value(v);   // Method of an array
      else if (!early && vlog_has_value(v) && !vlog_has_ref(v)) {
         elab_bind_hier_call(v);
         vlog_bind_patterns(v);
      }

      if (rw->subrs != NULL && vlog_has_value(v))
         hash_delete(rw->subrs, vlog_value(v));
      return v;
   case V_SYS_TCALL:
      return vlog_simp_readmem(v);
   case V_BASSIGN:
   case V_NBASSIGN:
      if (!early)
         elab_bind_handle(v, rw);
      // Fall-through
   case V_OP_ASSIGN:
   case V_ASSIGN:
   case V_FORCE:
      if (!early) {
         vlog_bind_patterns(v);
         elab_check_struct_types(v);
      }
      return v;
   case V_MEMBER_REF:
      {
         // The structure may be declared in the interface
         vlog_node_t base = vlog_value(v);
         while (vlog_kind(base) == V_MEMBER_REF
                || vlog_kind(base) == V_BIT_SELECT)
            base = vlog_value(base);

         vlog_node_t d;
         if (vlog_kind(base) == V_HIER_REF && vlog_has_ref(base)
             && (d = elab_find_member(v)) != NULL)
            vlog_set_ref(v, d);
         else if (!early && !vlog_has_ref(v)
                  && vlog_kind(base) == V_HIER_REF && vlog_has_ref(base))
            error_at(vlog_loc(v), "%pQ is not a member of a structure in "
                     "that instance", vlog_ident(v));
      }
      return v;
   case V_BIT_SELECT:
      {
         // The type may not have been known when this was checked
         vlog_node_t value = vlog_value(v);
         if (!early && vlog_kind(value) == V_HIER_REF && vlog_has_ref(value)
             && vlog_is_real(value)
             && vlog_params(v) > vlog_unpacked_dims(value))
            error_at(vlog_loc(v), "value of type 'real' cannot be indexed");
      }
      return v;
   case V_HIER_REF:
      if (v == rw->defparam)
         return v;
      else if (rw->bound != NULL && hset_contains(rw->bound, v))
         return v;   // Not the name of an item in the modport
      else if (vlog_is_virtual_ref(v))
         return v;
      else if (vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_VAR_DECL
               && vlog_ident(vlog_ref(v)) == vlog_instance_value_name()) {
         if (early)
            return v;
         else if (vlog_is_instance_value(v) || elab_is_interface_name(v, rw)) {
            elab_bind_instance_value(v, rw);
            return v;
         }

         // Variable in another instance
         vtype = vlog_type(vlog_ref(v));
      }
      break;
   default:
      return v;
   }

   vlog_node_t prefix = vlog_value(v);
   tree_t where = elab_first_scope(prefix, rw);
   if (where == NULL)
      return v;

   if (!elab_is_block_path(prefix, where)) {
      const int base_errors = error_count();

      vlog_node_t var = early ? NULL : elab_find_static(v, rw);
      if (var != NULL)
         return var;

      vlog_node_t m = elab_split_hier_ref(v);
      if (m != NULL) {
         vlog_node_t base = vlog_value(m);
         const bool is_elem = vlog_kind(base) == V_BIT_SELECT;
         vlog_node_t h =
            elab_rewrite_hier_ref_cb(is_elem ? vlog_value(base) : base, arg);

         if (vlog_kind(h) == V_HIER_REF && vlog_has_ref(h)) {
            vlog_node_t tf = vlog_ref(h);
            const vlog_kind_t kind = vlog_kind(tf);
            if (kind == V_TASK_DECL || kind == V_FUNC_DECL) {
               error_at(vlog_loc(v), "sorry, variables of subroutine %pQ "
                        "cannot be referenced from another module",
                        vlog_ident(tf));
               return v;
            }
         }

         if (vlog_kind(h) != V_HIER_REF || vlog_has_ref(h)) {
            if (is_elem)
               vlog_set_value(base, h);
            else
               vlog_set_value(m, h);

            vlog_node_t d = elab_find_member(m);
            if (d != NULL) {
               vlog_set_ref(m, d);
               return m;
            }

            vlog_node_t vm = early ? NULL : elab_virtual_member(m);
            if (vm != NULL)
               return vm;

            vlog_node_t size = elab_array_size(m);
            if (size != NULL)
               return size;

            if (!early && error_count() == base_errors
                && (vlog_kind(h) == V_MEMBER_REF
                    || (vlog_kind(h) == V_HIER_REF
                        && vlog_kind(vlog_ref(h)) == V_VAR_DECL
                        && !vlog_has_objects(vlog_ref(h))))) {
               error_at(vlog_loc(v), "%pQ is not a member of a structure in "
                        "that instance", vlog_ident(v));
               return v;
            }
         }
      }

      if (early || error_count() > base_errors)
         return v;
   }

   tree_t b = vlog_walk_mod_refs(prefix, where);
   if (b == NULL)
      return v;

   ident_t id = vlog_ident(v);

   vlog_node_t port = NULL, modport;
   if (!vlog_has_value(prefix)) {
      int nth;
      port = vlog_find_interface_port(where, vlog_mod_ref_name(prefix), &nth);
   }

   vlog_node_t entry = elab_modport_entry(port, b, id, &modport);
   if (entry != NULL && vlog_kind(entry) == V_PORT_DECL
       && vlog_has_value(entry)) {
      vlog_node_t value = vlog_value(entry);
      if (early && (vlog_kind(value) != V_REF || vlog_ident(value) != id))
         return v;   // The checks below need the original name
      else if (vlog_kind(value) != V_REF || vlog_ident(value) != id) {
         // Expression with a different name
         vlog_node_t copy = vlog_copy(value, NULL, NULL);
         modport_name_t mn = { .prefix = prefix, .bound = rw->bound };
         return vlog_rewrite(copy, NULL, elab_modport_name_cb, &mn);
      }
   }

   vlog_node_t vd = elab_find_decl(b, id);
   if (vd != NULL) {
      const vlog_kind_t kind = vlog_kind(vd);

      if (modport != NULL && entry == NULL && kind != V_LOCALPARAM) {
         if (early)
            return v;

         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
         diag_printf(d, "%pQ cannot be used here as it is not in modport %pQ "
                     "of interface %pQ", id, vlog_ident(modport),
                     vlog_ident2(vlog_block_body(b)));
         diag_hint(d, vlog_loc(modport), "modport declared here");
         diag_emit(d);
         return v;
      }

      switch (kind) {
      case V_FUNC_DECL:   // Name of hierarchical task or function call
      case V_TASK_DECL:
         if (!early)
            vlog_set_ref(v, vd);
         if (rw->subrs != NULL)
            hash_put(rw->subrs, v, vd);
         return v;
      case V_NET_DECL:
      case V_VAR_DECL:
         if (vtype != NULL) {
            vlog_node_t type = vlog_value_type(vd);
            if (!vlog_is_virtual_type(type)
                || vlog_ident(type) != vlog_ident(vtype)
                || !vlog_same_interface(vtype, type, NULL)) {
               error_at(vlog_loc(v), "%pQ is not compatible with virtual "
                        "interface %pQ", id, vlog_ident(vtype));
               return v;
            }
         }
         vlog_set_ref(v, vd);
         return v;
      case V_LOCALPARAM:
         {
            // Parameter value of that instance with its declared type
            vlog_node_t ref = vlog_new(V_REF);
            vlog_set_loc(ref, vlog_loc(v));
            vlog_set_ident(ref, id);
            vlog_set_ref(ref, vd);
            return ref;
         }
      default:
         if (!early) {
            diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
            diag_printf(d, "target of hierarchical reference must be a net "
                        "or variable");
            diag_hint(d, vlog_loc(vd), "%pQ refers to this object", id);
            diag_emit(d);
         }
         return v;
      }
   }

   vlog_node_t body = vlog_block_body(b);

   vlog_node_t name = body != NULL ? elab_find_enum_name(body, id) : NULL;
   if (name != NULL) {
      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_loc(ref, vlog_loc(v));
      vlog_set_ident(ref, id);
      vlog_set_ref(ref, name);
      return ref;
   }

   if (early)
      return v;

   // The name of a modport or of another instance is allowed in the
   // connection of an interface port, see elab_connect_interface
   if (body != NULL && elab_find_modport(body, id) != NULL)
      return v;

   block_list_t blocks = AINIT;
   elab_named_blocks(b, id, &blocks);

   const bool is_block = blocks.count > 0;
   ACLEAR(blocks);

   if (is_block)
      return v;

   tree_t h = tree_decl(b, 0);
   assert(tree_kind(h) == T_HIER);

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
   diag_printf(d, "name %pQ not found in %pQ", id, tree_ident(b));
   diag_hint(d, tree_loc(b), "%pQ is an instance of %pI", tree_ident(b),
             tree_ident(tree_ref(h)));
   diag_emit(d);

   return v;
}

static void elab_check_modport_target(vlog_node_t v, const elab_rewrite_t *rw)
{
   // An input of a modport cannot be the target of an assignment

   switch (vlog_kind(v)) {
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      elab_check_modport_target(vlog_value(v), rw);
      return;
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            elab_check_modport_target(vlog_param(v, i), rw);
      }
      return;
   case V_HIER_REF:
      if (vlog_is_virtual_ref(v))
         return;
      break;
   default:
      return;
   }

   vlog_node_t prefix = vlog_value(v);
   if (vlog_has_value(prefix)) {
      // The name may be split at the member of a structure
      while (vlog_has_value(vlog_value(prefix)))
         prefix = vlog_value(prefix);

      v = prefix;
      prefix = vlog_value(prefix);
   }

   ident_t name = elab_mod_ref_name(prefix);
   tree_t where = elab_first_scope(prefix, rw), b;
   if (name == NULL || where == NULL
       || (b = vlog_find_block(where, name)) == NULL)
      return;

   int nth;
   vlog_node_t modport, entry =
      elab_modport_entry(vlog_find_interface_port(where, name, &nth), b,
                         vlog_ident(v), &modport);

   if (entry != NULL && vlog_kind(entry) == V_PORT_DECL
       && vlog_subkind(entry) == V_PORT_INPUT) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "%pQ cannot be assigned as it is an input of modport "
                  "%pQ", vlog_ident(v), vlog_ident(modport));
      diag_hint(d, vlog_loc(entry), "input of the modport");
      diag_hint(d, vlog_loc(v), "assigned here");
      diag_emit(d);
   }
}

static void elab_modport_target_cb(vlog_node_t v, void *arg)
{
   switch (vlog_kind(v)) {
   case V_ASSIGN:
   case V_BASSIGN:
   case V_NBASSIGN:
   case V_OP_ASSIGN:
   case V_PREFIX:
   case V_POSTFIX:
      elab_check_modport_target(vlog_target(v), arg);
      break;
   case V_SYS_FCALL:
      if (vlog_subkind(v) == V_SYSTF_CAST)
         elab_check_modport_target(vlog_param(v, 0), arg);
      break;
   case V_METHOD_CALL:
   case V_ARRAY_METHOD:
      if (vlog_method_target(v) != NULL)
         elab_check_modport_target(vlog_method_target(v), arg);
      break;
   default:
      break;
   }
}

static void elab_subr_name_cb(vlog_node_t v, void *arg)
{
   // The name of a subroutine in another instance does not have a value

   vlog_node_t d = hash_get(arg, v);
   if (d == NULL)
      return;
   else if (vlog_kind(d) == V_FUNC_DECL && vlog_has_type(d))
      error_at(vlog_loc(v), "function %pQ must be called with parentheses",
               vlog_ident(d));
   else
      error_at(vlog_loc(v), "%s %pQ does not have a value",
               vlog_kind(d) == V_TASK_DECL ? "task" : "void function",
               vlog_ident(d));
}

static void elab_unbound_name_cb(vlog_node_t v, void *arg)
{
   bool *found = arg;
   *found |= !vlog_has_ref(v);
}

static void elab_fold_connections(elab_rewrite_t *rw)
{
   // The port maps in the instances were made from the expressions before
   // the names in them were known and selections of structure members are
   // new objects

   tree_t where = rw->scope->where;
   const int nstmts = tree_stmts(where);
   for (int i = 0; i < nstmts; i++) {
      tree_t b = tree_stmt(where, i);
      if (tree_kind(b) != T_BLOCK)
         continue;

      const int ndecls = tree_decls(b);
      for (int j = 0; j < ndecls; j++) {
         tree_t d = tree_decl(b, j);
         if (tree_kind(d) != T_VERILOG)
            continue;

         vlog_node_t map = tree_vlog(d);
         if (vlog_kind(map) != V_PORT_MAP)
            continue;

         bool found = false;
         vlog_visit_only(vlog_value(map), elab_unbound_name_cb, &found,
                         V_HIER_REF);

         if (found)
            vlog_rewrite(map, NULL, elab_rewrite_hier_ref_cb, rw);
      }
   }
}

static void elab_fold_hrefs(const elab_href_t *href, const elab_ctx_t *ctx)
{
   elab_rewrite_t rw = {
      .scope = href->scope,
      .bound = hset_new(4),
      .subrs = hash_new(16),
   };

   // Generate blocks were copied for elaboration and are resolved
   // separately
   const int nstmts = vlog_stmts(href->body);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(href->body, i);
      switch (vlog_kind(s)) {
      case V_GEN_BLOCK:
      case V_IF_GENERATE:
      case V_FOR_GENERATE:
      case V_DEFPARAM:
      case V_BIND:
      case V_NESTED:
         break;
      default:
         vlog_rewrite(s, NULL, elab_fold_index_cb, (void *)ctx);
         vlog_visit(s, elab_modport_target_cb, &rw);
         vlog_rewrite(s, NULL, elab_rewrite_hier_ref_cb, &rw);
         vlog_visit_only(s, elab_subr_name_cb, rw.subrs, V_HIER_REF);
         break;
      }
   }

   const int ndecls = vlog_decls(href->body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(href->body, i);
      vlog_rewrite(d, NULL, elab_fold_index_cb, (void *)ctx);
      vlog_visit(d, elab_modport_target_cb, &rw);
      vlog_rewrite(d, NULL, elab_rewrite_hier_ref_cb, &rw);
      vlog_visit_only(d, elab_subr_name_cb, rw.subrs, V_HIER_REF);
   }

   if (error_count() == 0)
      elab_fold_connections(&rw);

   hset_free(rw.bound);
   hash_free(rw.subrs);

   vlog_fold(href->body, ctx->mir, ctx->jit);
}

static void elab_root_cb(void *arg)
{
   elab_ctx_t *ctx = arg;

   for (int i = 0; i < ctx->nroots; i++) {
      vlog_node_t vlog = vlog_from_object(ctx->roots[i]);
      if (vlog != NULL && (vlog_global_flags(vlog) & VLOG_GF_HIER_REF))
         vlog_visit_only(vlog, elab_collect_paths_cb, ctx, V_HIER_REF);
   }

   for (int i = 0; i < ctx->nroots; i++) {
      tree_t vhdl = tree_from_object(ctx->roots[i]);
      if (vhdl != NULL)
         elab_vhdl_root(vhdl, ctx);

      vlog_node_t vlog = vlog_from_object(ctx->roots[i]);
      if (vlog != NULL)
         elab_verilog_root(vlog, ctx);
   }

   for (int i = 0; i < ctx->hrefs->count; i++)
      elab_fold_hrefs(&(ctx->hrefs->items[i]), ctx);

   ACLEAR(*ctx->hrefs);
}

static int elab_compar_modcache(const void *a, const void *b)
{
   const mod_cache_t *mc_a = a, *mc_b = b;

   if (mc_b->count < mc_a->count)
      return -1;
   else if (mc_b->count > mc_a->count)
      return 1;
   else
      return 0;
}

static void elab_print_stats(const elab_ctx_t *ctx)
{
   const unsigned count = hash_members(ctx->modcache);
   mod_cache_t *sorted LOCAL = xmalloc_array(count, sizeof(mod_cache_t));

   int pos = 0;
   const void *key;
   mod_cache_t *mc;
   for (hash_iter_t it = HASH_BEGIN;
        hash_iter(ctx->modcache, &it, &key, (void *)&mc); )
      sorted[pos++] = *mc;
   assert(pos == count);

   qsort(sorted, count, sizeof(mod_cache_t), elab_compar_modcache);

   nvc_printf("\n$bold$%-50s %10s %10s$$\n", "Design Unit", "Instances",
              "Unique");

   for (int i = 0; i < count; i++) {
      ident_t name = NULL;

      tree_t vhdl = tree_from_object(sorted[i].object);
      if (vhdl != NULL)
         name = tree_ident(vhdl);

      vlog_node_t vlog = vlog_from_object(sorted[i].object);
      if (vlog != NULL)
         name = vlog_ident(vlog);

      printf("%-50s %10d %10d\n", istr(name), sorted[i].count,
             sorted[i].unique);
   }

   printf("\n");
}

tree_t elab(object_t **top, int ntop, jit_t *jit, unit_registry_t *ur,
            mir_context_t *mc, cover_data_t *cover, sdf_file_t *sdf,
            rt_model_t *m)
{
   assert(ntop >= 1);

   opt_set_int(OPT_SDF_ANNOTATE, 0);

   make_new_arena();

   ident_t name = NULL;

   tree_t vhdl = tree_from_object(top[0]);
   if (vhdl != NULL)
      name = ident_prefix(tree_ident(vhdl), well_known(W_ELAB), '.');

   vlog_node_t vlog = vlog_from_object(top[0]);
   if (vlog != NULL)
      name = ident_prefix(vlog_ident(vlog), well_known(W_ELAB), '.');

   if (vhdl == NULL && vlog == NULL)
      fatal("top level is not a VHDL design unit or Verilog module");

   tree_t e = tree_new(T_ELAB);
   tree_set_ident(e, name);
   tree_set_loc(e, &(top[0]->loc));

   lib_t work = lib_work();

   href_list_t hrefs = AINIT;

   elab_binds_t binds = { .visited = hash_new(16) };

   elab_packages_t packages = {
      .visited = hset_new(16),
      .names   = hset_new(4),
   };

   elab_ctx_t ctx = {
      .out       = e,
      .roots     = top,
      .nroots    = ntop,
      .binds     = &binds,
      .packages  = &packages,
      .cover     = cover,
      .library   = work,
      .jit       = jit,
      .sdf       = sdf,
      .registry  = ur,
      .mir       = mc,
      .modcache  = hash_new(16),
      .blockcache = hash_new(16),
      .names     = hset_new(64),
      .paths     = hset_new(64),
      .mracache  = hash_new(16),
      .hrefs     = &hrefs,
      .dotted    = lib_name(work),
      .model     = m,
      .scope     = create_scope(m, e, NULL),
      .pool      = pool_new(),
   };

   lib_for_all(elab_find_library_binds, &ctx);

   if (error_count() == 0)
      call_with_model(m, elab_root_cb, &ctx);

   if (error_count() == 0)
      elab_check_binds(&ctx);

   // The first block must be the top-level unit
   for (int i = 0; i < packages.blocks.count; i++)
      tree_add_stmt(e, packages.blocks.items[i]);

   ACLEAR(packages.blocks);
   hset_free(packages.visited);
   hset_free(packages.names);

   ACLEAR(binds.list);
   hash_free(binds.visited);

   for (const sdf_file_t *s = sdf; s != NULL; s = s->next) {
      for (int i = 0; i < s->cells.count; i++) {
         const sdf_cell_t *cell = s->cells.items[i];
         if (cell->uses == 0 && cell->delays.count + cell->tchecks.count > 0
             && !icmp(cell->instance, "*")
             && (cell->instance == NULL
                 || strstr(istr(cell->instance), "\\.") == NULL))
            warnf("SDF: instance %s%s%s was not found in the design",
                  s->scope ? istr(s->scope) : "",
                  s->scope && cell->instance ? "." : "",
                  cell->instance ? istr(cell->instance) : "");
      }
   }

   if (opt_get_int(OPT_ELAB_STATS))
      elab_print_stats(&ctx);

   const void *key;
   void *value;
   for (hash_iter_t it = HASH_BEGIN;
        hash_iter(ctx.modcache, &it, &key, &value); ) {
      mod_cache_t *mc = value;
      ghash_free(mc->instances);
      if (mc->specials != NULL)
         ghash_free(mc->specials);
      if (mc->types != NULL)
         ghash_free(mc->types);
   }

   hash_free(ctx.modcache);
   hash_free(ctx.blockcache);
   hset_free(ctx.names);
   hset_free(ctx.paths);
   hash_free(ctx.mracache);
   pool_free(ctx.pool);

   if (error_count() > 0)
      return NULL;

   if (opt_get_verbose(OPT_ELAB_VERBOSE, NULL))
      dump(e);

   for (generic_list_t *it = generic_override, *tmp; it != NULL; it = tmp) {
      if (it->uses == 0)
         warnf("generic value for %pI not used", it->name);

      tmp = it->next;
      free(it->value);
      free(it);
   }

   generic_override = NULL;

   ident_t b0_name = tree_ident(tree_stmt(e, 0));
   ident_t vu_name = ident_prefix(lib_name(ctx.library), b0_name, '.');
   unit_registry_flush(ur, vu_name);

   freeze_global_arena();
   return e;
}
