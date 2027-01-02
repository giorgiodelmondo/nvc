//
//  Copyright (C) 2025-2026 Nick Gasson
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
#include "diag.h"
#include "hash.h"
#include "ident.h"
#include "mask.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-symtab.h"
#include "vlog/vlog-util.h"

#include <assert.h>

static void resolve_pattern(vlog_node_t v, vlog_node_t dt);

static bool is_incomplete_pattern(vlog_node_t v)
{
   // The type is that of a type parameter or not known yet
   if (vlog_kind(v) != V_PATTERN_EXPR)
      return false;
   else if (!vlog_has_type(v))
      return true;
   else if (vlog_has_dynamic_dims(vlog_type(v))) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         if (is_incomplete_pattern(vlog_right(vlog_param(v, i))))
            return true;
      }

      return false;
   }
   else
      return vlog_kind(vlog_type(v)) == V_TYPE_DECL;
}

static bool is_array_pattern(vlog_node_t v)
{
   // The type has the dimensions in the declaration of an array: these
   // may be different in each instance
   if (vlog_kind(v) != V_PATTERN_EXPR || !vlog_has_type(v))
      return false;

   vlog_node_t dt = vlog_type(v);
   return vlog_kind(dt) == V_DATA_TYPE && vlog_ranges(dt) > 0
      && vlog_subkind(vlog_range(dt, 0)) != V_DIM_PACKED;
}

static bool is_unresolved_key(vlog_node_t key)
{
   // The name of a member or of a data type if there is no such member

   return vlog_kind(key) == V_REF
      && (!vlog_has_ref(key) || is_data_type(vlog_ref(key)));
}

static vlog_node_t copy_pattern(vlog_node_t v)
{
   // Copy an assignment pattern without a type as the original may be used
   // by several instances

   vlog_node_t copy = vlog_new(V_PATTERN_EXPR);
   vlog_set_loc(copy, vlog_loc(v));

   if (vlog_has_value(v))
      vlog_set_value(copy, vlog_value(v));

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i), right = vlog_right(item);
      if (is_incomplete_pattern(right) || is_array_pattern(right))
         right = copy_pattern(right);

      vlog_node_t new = vlog_new(V_PATTERN_ITEM);
      vlog_set_loc(new, vlog_loc(item));
      vlog_set_right(new, right);

      if (vlog_has_left(item)) {
         vlog_node_t key = vlog_left(item);
         if (is_unresolved_key(key)) {
            // Will refer to a member of the structure
            vlog_node_t ref = vlog_new(V_REF);
            vlog_set_loc(ref, vlog_loc(key));
            vlog_set_ident(ref, vlog_ident(key));
            if (vlog_has_ref(key))
               vlog_set_ref(ref, vlog_ref(key));   // May be a data type
            key = ref;
         }

         vlog_set_left(new, key);
      }

      vlog_add_param(copy, new);
   }

   return copy;
}

static vlog_node_t pattern_to_list(vlog_node_t v)
{
   // List of the elements of an array which does not have a type that can
   // be used for an assignment pattern

   vlog_node_t list = vlog_new(V_CONCAT);
   vlog_set_loc(list, vlog_loc(v));

   const int nparams = vlog_params(v);
   bool valid = !vlog_has_value(v);
   for (int i = 0; valid && i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i), right = vlog_right(item);
      if (!vlog_has_left(item) || vlog_kind(vlog_left(item)) != V_EMPTY)
         valid = false;
      else if (vlog_kind(right) == V_PATTERN_EXPR && !vlog_has_type(right))
         vlog_add_param(list, pattern_to_list(right));
      else
         vlog_add_param(list, right);
   }

   if (!valid)
      error_at(vlog_loc(v), "sorry, only a list of elements is supported for "
               "an array parameter of this type");

   return list;
}

static bool has_parameter(vlog_node_t mod, ident_t name)
{
   const int ndecls = vlog_decls(mod);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(mod, i);
      if (vlog_kind(d) == V_PARAM_DECL && vlog_ident(d) == name)
         return true;
   }

   return false;
}

static vlog_node_t bind_parameter(vlog_node_t decl, int nth, vlog_node_t inst)
{
   vlog_node_t value = NULL;
   if (vlog_has_value(decl))
      value = vlog_value(decl);

   if (inst != NULL) {
      vlog_node_t p;
      const int nparams = vlog_params(inst);
      if (nth < nparams && !vlog_has_ident((p = vlog_param(inst, nth))))
         value = vlog_value(p);
      else {
         ident_t id = vlog_ident(decl);
         for (int i = 0; i < nparams; i++) {
            p = vlog_param(inst, i);
            if (!vlog_has_ident(p))
               continue;
            else if (vlog_ident(p) != id || !vlog_has_value(p))
               continue;

            value = vlog_value(p);
            break;
         }
      }
   }

   if (value == NULL) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(inst));
      diag_printf(d, "missing value for parameter %s", istr(vlog_ident(decl)));
      diag_hint(d, vlog_loc(decl), "parameter declared here");
      diag_emit(d);
      return NULL;
   }

   if (is_data_type(value)) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(inst));
      diag_printf(d, "the value of parameter %pQ cannot be a data type",
                  vlog_ident(decl));
      diag_hint(d, vlog_loc(decl), "parameter declared here");
      diag_emit(d);
      return NULL;
   }

   if (vlog_kind(value) == V_REF) {
      vlog_node_t decl = vlog_ref(value);
      if (vlog_kind(decl) == V_LOCALPARAM && vlog_ranges(decl) == 0
          && !vlog_is_fill(vlog_value(decl)))
         value = vlog_value(decl);
   }

   if (vlog_ranges(decl) == 0 && vlog_is_array(value)) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(inst ?: decl));
      diag_printf(d, "the value of parameter %pQ cannot be an array",
                  vlog_ident(decl));
      diag_hint(d, vlog_loc(decl), "parameter declared here");
      diag_emit(d);
      return NULL;
   }

   vlog_node_t local = vlog_new(V_LOCALPARAM);
   vlog_set_loc(local, vlog_loc(decl));
   vlog_set_ident(local, vlog_ident(decl));
   vlog_set_type(local, vlog_type(decl));

   const int nranges = vlog_ranges(decl);
   for (int i = 0; i < nranges; i++)
      vlog_add_range(local, vlog_range(decl, i));

   const bool untyped =
      vlog_kind(value) == V_PATTERN_EXPR && !vlog_has_type(value);

   if (untyped) {
      vlog_node_t dt = vlog_type(decl);
      const bool implicit = is_implicit_data_type(dt) && vlog_ranges(dt) == 0;

      if (nranges > 0 && (implicit || vlog_is_real(dt)))
         value = pattern_to_list(value);
      else {
         value = copy_pattern(value);
         resolve_pattern(value, implicit ? NULL : vlog_value_type(local));
      }
   }

   vlog_set_value(local, value);

   if (untyped || (nranges > 0 && inst != NULL))
      vlog_check(local);   // Could not be checked during analysis

   return local;
}

typedef struct {
   vlog_node_t  block;
   hset_t      *names;
   bool         nested;    // Module inside another module
   hash_t      *enums;     // Enumerations that depend on a parameter
} block_copy_t;

typedef struct {
   hset_t *visited;
   bool    found;
} find_param_t;

static void find_param_cb(vlog_node_t v, void *ctx);

static void find_param(vlog_node_t v, find_param_t *fp)
{
   if (!fp->found && !hset_contains(fp->visited, v)) {
      hset_insert(fp->visited, v);
      vlog_visit(v, find_param_cb, fp);
   }
}

static void find_param_cb(vlog_node_t v, void *ctx)
{
   find_param_t *fp = ctx;

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         switch (vlog_kind(d)) {
         case V_PARAM_DECL:
         case V_GENVAR_DECL:
            fp->found = true;
            break;
         case V_LOCALPARAM:
            find_param(d, fp);
            break;
         case V_ENUM_NAME:
            find_param(vlog_type(d), fp);
            break;
         default:
            break;
         }
      }
      break;
   case V_USER_FCALL:
      fp->found = true;   // Functions are always copied
      break;
   case V_DATA_TYPE:
   case V_TYPE_DECL:
   case V_ENUM_DECL:
   case V_VAR_DECL:
   case V_LOCALPARAM:
   case V_CAST:
   case V_PATTERN_EXPR:
      if (vlog_has_type(v))
         find_param(vlog_type(v), fp);
      break;
   default:
      break;
   }
}

static bool is_dependent_enum(vlog_node_t v, block_copy_t *bc)
{
   // The names of an enumeration refer to its type and must be copied
   // together with it

   if (bc->enums == NULL)
      bc->enums = hash_new(16);

   static const char yes, no;
   const void *known = hash_get(bc->enums, v);
   if (known == NULL) {
      find_param_t fp = { .visited = hset_new(16) };
      find_param(v, &fp);
      hset_free(fp.visited);

      hash_put(bc->enums, v, (void *)(known = fp.found ? &yes : &no));
   }

   return known == &yes;
}

static bool is_class_or_method(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_CLASS_DECL:
      return true;
   case V_FUNC_DECL:
   case V_TASK_DECL:
      return !!(vlog_flags(v) & VLOG_F_METHOD);
   default:
      return false;
   }
}

static bool copy_stop_pred(vlog_node_t v, void *ctx)
{
   // There is only one copy of the classes declared outside a block as the
   // objects must have the same type everywhere

   block_copy_t *bc = ctx;
   return bc->names != NULL && is_class_or_method(v)
      && !hset_contains(bc->names, v);
}

static void hier_names_cb(vlog_node_t v, void *ctx)
{
   block_copy_t *bc = ctx;

   switch (vlog_kind(v)) {
   case V_MOD_REF:
   case V_MIN_TYP_MAX:
      hset_insert(bc->names, v);
      break;
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_TYPE_DECL:
   case V_LOCALPARAM:
   case V_PARAM_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_TASK_DECL:
   case V_CLASS_DECL:
   case V_CAST:
   case V_PORT_DECL:
   case V_PATH_DECL:
   case V_PATH_DELAY:
      if (bc->nested || is_class_or_method(v))
         hset_insert(bc->names, v);

      if (vlog_kind(v) != V_TASK_DECL && vlog_kind(v) != V_CLASS_DECL
          && vlog_kind(v) != V_PATH_DECL && vlog_kind(v) != V_PATH_DELAY
          && vlog_has_type(v)) {
         vlog_node_t type = vlog_type(v);
         if (vlog_kind(type) != V_TYPE_DECL
             && vlog_kind(type) != V_CLASS_DECL)
            vlog_visit(type, hier_names_cb, ctx);
      }
      break;
   default:
      break;
   }
}

static bool copy_instance_pred(vlog_node_t v, void *ctx)
{
   block_copy_t *bc = ctx;

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v))
         return false;   // Key of a pattern with an unknown type

      switch (vlog_kind(vlog_ref(v))) {
      case V_PARAM_DECL:
      case V_GENVAR_DECL:
         return true;
      default:
         return false;
      }
   case V_MOD_REF:
      // Do not copy the declarations outside a block that contain a
      // hierarchical name
      return bc->names == NULL || hset_contains(bc->names, v);
   case V_INTERFACE_PORT:
   case V_MODPORT:
      return bc->names == NULL || bc->nested;
   case V_FUNC_DECL:
   case V_TASK_DECL:
   case V_CLASS_DECL:
      return !bc->nested || hset_contains(bc->names, v);
   case V_PORT_DECL:
      // An inout port may be at the start and at the end of a path
      if (!vlog_has_ref(v) || vlog_kind(vlog_ref(v)) != V_NET_DECL
          || !vlog_has_delay(vlog_ref(v)))
         return false;
      return bc->names == NULL || hset_contains(bc->names, v);
   case V_NET_DECL:
      if (!vlog_has_delay(v))
         return false;
      // Fall-through
   case V_PATH_DECL:
   case V_PATH_DELAY:
      // The module paths and the nets at the end refer to each other
      return bc->names == NULL || hset_contains(bc->names, v);
   case V_MIN_TYP_MAX:
      // Replaced by one of its values, see vlog_fold
      return bc->names == NULL || hset_contains(bc->names, v);
   case V_ENUM_DECL:
      return is_dependent_enum(v, bc);
   case V_ENUM_NAME:
      return is_dependent_enum(vlog_type(v), bc);
   default:
      return false;
   }
}

static vlog_node_t fixup_refs_cb(vlog_node_t v, void *ctx)
{
   hash_t *map = ctx;

   if (vlog_kind(v) == V_REF && vlog_has_ref(v)) {
      vlog_node_t new = hash_get(map, vlog_ref(v));
      if (new != NULL)
         vlog_set_ref(v, new);
   }

   return v;
}

static void rename_tf_decls(vlog_node_t v, ident_t prefix)
{
   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      switch (vlog_kind(d)) {
      case V_FUNC_DECL:
      case V_TASK_DECL:
      case V_CLASS_DECL:
         vlog_set_ident2(d, prefix);
         break;
      default:
         break;
      }
   }
}

static void rewrite_nested(vlog_node_t v, vlog_rewrite_pre_fn_t pre_fn,
                           vlog_rewrite_post_fn_t post_fn, void *ctx)
{
   // Modules declared inside other modules are not visited with these

   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(v, i);
      if (vlog_kind(s) == V_NESTED) {
         vlog_node_t mod = vlog_ref(s);
         vlog_rewrite(mod, pre_fn, post_fn, ctx);
         rewrite_nested(mod, pre_fn, post_fn, ctx);
      }
   }
}

vlog_node_t vlog_new_instance(vlog_node_t mod, vlog_node_t inst, ident_t id)
{
   vlog_node_t v = vlog_new(V_INST_BODY);
   vlog_set_ident(v, id);
   vlog_set_loc(v, vlog_loc(inst ?: mod));

   switch (vlog_kind(mod)) {
   case V_MODULE:
      vlog_set_ident2(v, vlog_ident2(mod));
      vlog_set_ival(v, vlog_ival(mod));
      vlog_set_flags(v, vlog_flags(mod));
      break;
   case V_PRIMITIVE:
   case V_PROGRAM:
      vlog_set_ident2(v, vlog_ident2(mod));
      break;
   case V_GEN_BLOCK:
      vlog_set_ident2(v, vlog_ident(mod));
      vlog_set_flags(v, VLOG_F_GENERATE);
      break;
   default:
      should_not_reach_here();
   }

   // The declarations in the enclosing module must not be copied
   const bool nested =
      vlog_kind(mod) == V_MODULE && (vlog_flags(mod) & VLOG_F_NESTED);

   block_copy_t bc = { .block = mod, .nested = nested };
   if (nested || vlog_kind(mod) == V_GEN_BLOCK) {
      bc.names = hset_new(16);
      vlog_visit(mod, hier_names_cb, &bc);
   }

   vlog_node_t copy =
      vlog_copy_partial(mod, copy_instance_pred, copy_stop_pred, &bc);

   if (bc.names != NULL)
      hset_free(bc.names);
   if (bc.enums != NULL)
      hash_free(bc.enums);

   hash_t *map = hash_new(16);

   switch (vlog_kind(mod)) {
   case V_MODULE:
   case V_PRIMITIVE:
      {
         const int nports = vlog_ports(copy);
         for (int i = 0; i < nports; i++) {
            // Interface ports are bound to an instance during elaboration
            // and have no value of their own
            vlog_node_t p = vlog_port(copy, i);
            if (vlog_kind(vlog_ref(p)) != V_INTERFACE_PORT)
               vlog_add_port(v, p);
         }
      }
      break;
   default:
      break;
   }

   int pidx = 0;
   const int ndecls = vlog_decls(copy);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(copy, i);
      switch (vlog_kind(d)) {
      case V_PARAM_DECL:
         {
            vlog_node_t local = bind_parameter(d, pidx++, inst);
            if (local != NULL) {
               vlog_add_decl(v, local);
               hash_put(map, d, local);
            }
         }
         break;
      default:
         vlog_add_decl(v, d);
         break;
      }
   }

   if (inst != NULL) {
      const int nparams = vlog_params(inst);
      int nvalues = 0;
      for (int i = 0; i < nparams; i++) {
         // No value is assigned in ".name()"
         vlog_node_t p = vlog_param(inst, i);
         nvalues += !vlog_has_ident(p) || vlog_has_value(p);
      }

      if (pidx < nvalues)
         error_at(vlog_loc(inst), "module %s has %d parameter%s but %d "
                  "values given", istr(vlog_ident2(mod)), pidx,
                  pidx != 1 ? "s" : "", nvalues);

      for (int i = 0; i < nparams; i++) {
         vlog_node_t p = vlog_param(inst, i);
         if (vlog_has_ident(p) && !has_parameter(mod, vlog_ident(p))) {
            error_at(vlog_loc(p), "module %s has no parameter %pQ",
                     istr(vlog_ident2(mod)), vlog_ident(p));
            break;
         }
      }
   }

   const int nstmts = vlog_stmts(copy);
   for (int i = 0; i < nstmts; i++)
      vlog_add_stmt(v, vlog_stmt(copy, i));

   rename_tf_decls(v, id);

   vlog_rewrite(v, NULL, fixup_refs_cb, map);
   rewrite_nested(v, NULL, fixup_refs_cb, map);

   hash_free(map);
   return v;
}

static bool copy_generate_pred(vlog_node_t v, void *ctx)
{
   block_copy_t *bc = ctx;

   switch (vlog_kind(v)) {
   case V_REF:
      return vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_GENVAR_DECL;
   case V_MOD_REF:
      // Hierarchical names inside the block are bound to a different
      // object in each copy
      return hset_contains(bc->names, v);
   case V_GEN_BLOCK:
      return v == bc->block;
   case V_FUNC_DECL:
   case V_TASK_DECL:
   case V_CLASS_DECL:
      return true;
   case V_ENUM_DECL:
      return is_dependent_enum(v, bc);
   case V_ENUM_NAME:
      return is_dependent_enum(vlog_type(v), bc);
   default:
      return false;
   }
}

vlog_node_t vlog_generate_instance(vlog_node_t v, vlog_node_t genvar,
                                   int32_t value, ident_t prefix)
{
   assert(vlog_kind(v) == V_GEN_BLOCK);
   assert(vlog_kind(genvar) == V_GENVAR_DECL);

   block_copy_t bc = { .block = v, .names = hset_new(16) };
   vlog_visit(v, hier_names_cb, &bc);

   vlog_node_t copy =
      vlog_copy_partial(v, copy_generate_pred, copy_stop_pred, &bc);

   hset_free(bc.names);
   if (bc.enums != NULL)
      hash_free(bc.enums);

   ident_t id = ident_sprintf("%s[%d]", istr(vlog_ident(v)), value);
   vlog_set_ident(copy, id);

   vlog_node_t num = vlog_new(V_NUMBER);
   vlog_set_number(num, number_from_int(value));
   vlog_set_loc(num, vlog_loc(genvar));

   vlog_node_t lp = vlog_new(V_LOCALPARAM);
   vlog_set_ident(lp, vlog_ident(genvar));
   vlog_set_type(lp, vlog_type(genvar));
   vlog_set_value(lp, num);

   vlog_add_decl(copy, lp);

   rename_tf_decls(copy, ident_prefix(prefix, id, '.'));

   hash_t *map = hash_new(4);
   hash_put(map, genvar, lp);

   vlog_rewrite(copy, NULL, fixup_refs_cb, map);

   hash_free(map);
   return copy;
}

static vlog_node_t complete_types_cb(vlog_node_t v, void *ctx)
{
   if (vlog_kind(v) != V_DATA_TYPE)
      return v;

   const vlog_flags_t flags = vlog_flags(v);
   if (!(flags & VLOG_F_TYPE_PARAM))
      return v;

   vlog_clear_flags(v, VLOG_F_TYPE_PARAM);

   vlog_node_t elem = vlog_type(v);
   if (!vlog_make_packed_array(v, elem)) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "packed dimensions cannot be used with this type");
      diag_hint(d, vlog_loc(elem), "type of the elements");
      diag_emit(d);
   }

   return v;
}

static void resolve_members_cb(vlog_node_t v, void *ctx)
{
   // The prefix is resolved first as the nodes are visited in post-order
   if (!vlog_has_ref(v) && vlog_get_type(vlog_value(v)) != NULL)
      vlog_symtab_lookup(NULL, v);
   else if (!vlog_has_ref(v) && error_count() == 0)
      error_at(vlog_loc(v), "prefix is not a struct, union, or class");
}

static void resolve_pattern(vlog_node_t v, vlog_node_t dt)
{
   vlog_set_type(v, dt);

   if (dt == NULL) {
      if (error_count() == 0)
         error_at(vlog_loc(v), "cannot determine type of assignment pattern");
      return;
   }

   const vlog_kind_t kind = vlog_kind(dt);
   const bool is_record = kind == V_STRUCT_DECL || kind == V_UNION_DECL;

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i), elem = vlog_element_type(dt, i);

      if (vlog_has_left(item)) {
         vlog_node_t key = vlog_left(item);
         if (is_data_type(key))
            elem = key;
         else if (is_unresolved_key(key)) {
            vlog_node_t type = vlog_has_ref(key) ? vlog_ref(key) : NULL;
            bool found = false;

            if (!is_record && type == NULL) {
               error_at(vlog_loc(key), "cannot use structure pattern key with "
                        "this data type");
               return;
            }

            const int ndecls = is_record ? vlog_decls(dt) : 0;
            for (int j = 0; j < ndecls; j++) {
               vlog_node_t d = vlog_decl(dt, j);
               if (vlog_ident(d) == vlog_ident(key)) {
                  vlog_set_ref(key, (elem = d));
                  found = true;
                  break;
               }
            }

            if (!found && type != NULL)
               vlog_set_left(item, (elem = type));
            else if (!found) {
               diag_t *d = diag_new(DIAG_ERROR, vlog_loc(key));
               diag_printf(d, "struct or union has no field %pQ",
                           vlog_ident(key));
               diag_hint(d, vlog_loc(dt), "data type declared here");
               diag_emit(d);
               return;
            }
         }
      }

      vlog_node_t right = vlog_right(item);
      if (is_incomplete_pattern(right)
          || (elem != NULL && is_array_pattern(right)))
         resolve_pattern(right, elem ? vlog_value_type(elem) : NULL);
   }
}

static void resolve_operand(vlog_node_t v, vlog_node_t target)
{
   // Assignment pattern on the right hand side of an assignment, also as an
   // operand of the conditional operator

   if (vlog_kind(v) == V_COND_EXPR) {
      resolve_operand(vlog_left(v), target);
      resolve_operand(vlog_right(v), target);
   }
   else if (vlog_kind(v) == V_PATTERN_EXPR && vlog_has_type(v)
            && vlog_kind(vlog_type(v)) == V_TYPE_DECL)
      resolve_pattern(v, vlog_value_type(target));
}

static bool is_remote_object(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_HIER_REF:
      return vlog_has_ref(v);
   case V_BIT_SELECT:
   case V_MEMBER_REF:
      return is_remote_object(vlog_value(v));
   default:
      return false;
   }
}

static vlog_node_t bind_pattern(vlog_node_t v, vlog_node_t target)
{
   // The nodes may belong to a library so a copy is changed

   if (is_incomplete_pattern(v)
       || (is_array_pattern(v) && is_remote_object(target))) {
      vlog_node_t copy = copy_pattern(v);
      resolve_pattern(copy, vlog_value_type(target));
      return copy;
   }
   else if (vlog_kind(v) == V_COND_EXPR) {
      vlog_node_t left = bind_pattern(vlog_left(v), target);
      vlog_node_t right = bind_pattern(vlog_right(v), target);
      if (left == vlog_left(v) && right == vlog_right(v))
         return v;

      vlog_node_t copy = vlog_new(V_COND_EXPR);
      vlog_set_loc(copy, vlog_loc(v));
      vlog_set_value(copy, vlog_value(v));
      vlog_set_left(copy, left);
      vlog_set_right(copy, right);
      return copy;
   }
   else
      return v;
}

vlog_node_t vlog_bind_connection(vlog_node_t v, vlog_node_t port)
{
   // The type of an assignment pattern connected to a port is that of the
   // port

   if (vlog_kind(v) != V_PATTERN_EXPR || vlog_has_type(v))
      return v;

   const unsigned base_errors = error_count();

   vlog_node_t conn = vlog_new(V_PORT_CONN);
   vlog_set_loc(conn, vlog_loc(v));
   vlog_set_ident(conn, vlog_ident(port));
   vlog_set_value(conn, bind_pattern(v, port));

   // Could not be checked during analysis
   if (error_count() == base_errors)
      vlog_check(conn);

   return error_count() == base_errors ? vlog_value(conn) : NULL;
}

void vlog_bind_patterns(vlog_node_t v)
{
   // The target of an assignment or the subroutine in a call has been bound
   // to an object in another scope with the type of a parameter there

   switch (vlog_kind(v)) {
   case V_BASSIGN:
   case V_OP_ASSIGN:
   case V_NBASSIGN:
   case V_ASSIGN:
   case V_FORCE:
      {
         vlog_node_t value = vlog_value(v);
         vlog_node_t new = bind_pattern(value, vlog_target(v));
         if (new != value)
            vlog_set_value(v, new);
      }
      break;
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         const int nparams = MIN(vlog_params(v), vlog_ports(d));
         for (int i = 0; i < nparams; i++) {
            vlog_node_t p = vlog_param(v, i);
            vlog_node_t new = bind_pattern(p, vlog_port(d, i));
            if (new != p)
               vlog_set_param(v, i, new);
         }
      }
      break;
   default:
      break;
   }
}

static void resolve_patterns_cb(vlog_node_t v, void *ctx)
{
   // The type of an incomplete pattern is that of the type parameter

   switch (vlog_kind(v)) {
   case V_BASSIGN:
   case V_OP_ASSIGN:
   case V_NBASSIGN:
   case V_ASSIGN:
      resolve_operand(vlog_value(v), vlog_target(v));
      break;
   case V_PATTERN_EXPR:
      if (!vlog_has_type(v))
         break;
      else if (vlog_has_dynamic_dims(vlog_type(v)))
         resolve_pattern(v, vlog_type(v));
      else if (vlog_kind(vlog_type(v)) == V_TYPE_DECL)
         resolve_pattern(v, vlog_get_type(vlog_type(v)));
      else if (vlog_kind(vlog_type(v)) == V_DATA_TYPE)
         resolve_pattern(v, vlog_type(v));   // May have incomplete elements
      break;
   default:
      break;
   }
}

static vlog_node_t replace_nets_cb(vlog_node_t v, void *ctx)
{
   return hash_get(ctx, v) ?: v;
}

static vlog_node_t fix_port_nets(vlog_node_t mod)
{
   // A port with the type of a parameter is a variable if the value of the
   // parameter is not a type that a net can have

   hash_t *map = NULL;
   const int nports = vlog_ports(mod);
   for (int i = 0; i < nports; i++) {
      vlog_node_t port = vlog_ref(vlog_port(mod, i));
      if (vlog_kind(port) != V_PORT_DECL || !vlog_has_ref(port))
         continue;

      vlog_node_t net = vlog_ref(port);
      if (vlog_kind(net) != V_NET_DECL || is_net_data_type(vlog_type(net)))
         continue;

      vlog_node_t var = vlog_new(V_VAR_DECL);
      vlog_set_loc(var, vlog_loc(net));
      vlog_set_ident(var, vlog_ident(net));
      vlog_set_type(var, vlog_type(net));

      const int nranges = vlog_ranges(net);
      for (int j = 0; j < nranges; j++)
         vlog_add_range(var, vlog_range(net, j));

      if (map == NULL)
         map = hash_new(16);

      hash_put(map, net, var);
      vlog_set_ref(port, var);
   }

   if (map != NULL) {
      mod = vlog_rewrite(mod, NULL, replace_nets_cb, map);
      hash_free(map);
   }

   return mod;
}

static vlog_node_t resolve_types(vlog_node_t mod)
{
   // Complete the parts which depend on the values of type parameters

   mod = vlog_rewrite(mod, NULL, complete_types_cb, NULL);
   mod = fix_port_nets(mod);
   vlog_visit_only(mod, resolve_members_cb, NULL, V_MEMBER_REF);
   mod = vlog_rewrite(mod, resolve_patterns_cb, NULL, NULL);

   const int nstmts = vlog_stmts(mod);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(mod, i);
      if (vlog_kind(s) == V_NESTED)
         vlog_set_ref(s, resolve_types(vlog_ref(s)));
   }

   return mod;
}

vlog_node_t vlog_specialise(vlog_node_t mod, vlog_node_t *inst)
{
   // Make a copy of a module with type parameters where these have the
   // values from the instance.  The instance is replaced by one without the
   // values of the type parameters.

   assert(vlog_has_type_params(mod));

   vlog_node_t copy = vlog_copy(mod, NULL, NULL);

   vlog_node_t list = vlog_new(V_INST_LIST);
   vlog_set_loc(list, vlog_loc(*inst));
   vlog_set_ident(list, vlog_ident(*inst));

   const int nstmts = vlog_stmts(*inst);
   for (int i = 0; i < nstmts; i++)
      vlog_add_stmt(list, vlog_stmt(*inst, i));

   const int nparams = vlog_params(*inst);
   LOCAL_BIT_MASK used;
   mask_init(&used, nparams);

   int pos = 0;
   bool partial = false;
   const int ndecls = vlog_decls(copy);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(copy, i);
      const vlog_kind_t kind = vlog_kind(d);
      if (kind == V_PARAM_DECL) {
         pos++;
         continue;
      }
      else if (kind != V_TYPE_DECL || !(vlog_flags(d) & VLOG_F_TYPE_PARAM))
         continue;

      // The type is taken from an interface and not from the instance
      const bool is_iface = vlog_has_value(d);
      const int nth = is_iface ? -1 : pos++;

      vlog_node_t value = NULL;
      for (int j = 0; j < nparams; j++) {
         vlog_node_t p = vlog_param(*inst, j);
         if (vlog_has_ident(p) ? vlog_ident(p) == vlog_ident(d) : j == nth) {
            mask_set(&used, j);

            if (!vlog_has_value(p))
               continue;

            value = vlog_value(p);
            break;
         }
      }

      if (value == NULL && is_iface) {
         partial = true;
         continue;
      }
      else if (value != NULL && !is_data_type(value)) {
         diag_t *e = diag_new(DIAG_ERROR, vlog_loc(value));
         diag_printf(e, "the value of parameter %pQ must be a data type",
                     vlog_ident(d));
         diag_hint(e, vlog_loc(d), "parameter declared here");
         diag_emit(e);
      }
      else if (is_iface && vlog_has_unpacked_dims(value))
         error_at(vlog_loc(d), "sorry, an unpacked array type cannot be "
                  "taken from an interface");
      else if (value != NULL && vlog_has_unpacked_dims(value))
         error_at(vlog_loc(*inst), "sorry, unpacked array types are not "
                  "supported for parameters");
      else if (value != NULL) {
         vlog_check_type_kind(d, value, vlog_loc(*inst));
         vlog_set_type(d, value);
      }
      else if (is_implicit_data_type(vlog_type(d))) {
         diag_t *e = diag_new(DIAG_ERROR, vlog_loc(*inst));
         diag_printf(e, "missing value for parameter %pQ", vlog_ident(d));
         diag_hint(e, vlog_loc(d), "parameter declared here");
         diag_emit(e);
      }

      vlog_clear_flags(d, VLOG_F_TYPE_PARAM);

      if (is_iface) {
         // The hierarchical name would be copied for each generate block
         // together with every object of this type
         vlog_node_t empty = vlog_new(V_EMPTY);
         vlog_set_loc(empty, vlog_loc(d));
         vlog_set_value(d, empty);
      }
   }

   for (int i = 0; i < nparams; i++) {
      if (mask_test(&used, i))
         continue;

      vlog_node_t p = vlog_param(*inst, i);
      if (!vlog_has_ident(p) && i >= pos) {
         error_at(vlog_loc(*inst), "module %s has %d parameter%s but %d "
                  "values given", istr(vlog_ident2(mod)), pos,
                  pos != 1 ? "s" : "", nparams);
         break;
      }
      else if (vlog_has_ident(p) && !has_parameter(mod, vlog_ident(p))) {
         error_at(vlog_loc(p), "module %s has no parameter %pQ",
                  istr(vlog_ident2(mod)), vlog_ident(p));
         break;
      }

      vlog_add_param(list, p);
   }

   *inst = list;

   if (partial)
      return copy;   // See elab_interface_types

   return resolve_types(copy);
}
