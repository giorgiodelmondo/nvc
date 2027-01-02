//
//  Copyright (C) 2022-2026  Nick Gasson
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
#include "vlog/vlog-dpi.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-util.h"
#include "vpi/vpi-model.h"

#include <assert.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static unsigned repeat_depth;   // Inside a loop, subroutine or always

typedef uint32_t type_mask_t;
#define TM(x) (1u << (x))
#define TM_ERROR  0
#define TM_ANY    ~0u
#define TM_EMPTY  TM(31)
#define TM_CONST  TM(30)
#define TM_CLASS  TM(29)
#define TM_STRUCT TM(28)
#define TM_UNION  TM(27)
#define TM_ENUM   TM(26)
#define TM_INTEGRAL \
   (TM(DT_LOGIC) | TM(DT_INTEGER) | TM(DT_BYTE) | TM(DT_SHORTINT) \
    | TM(DT_INT) | TM(DT_LONGINT) | TM(DT_TIME) | TM(DT_BIT) | TM_ENUM \
    | TM(DT_IMPLICIT))
#define TM_REAL (TM(DT_REAL) | TM(DT_SHORTREAL))
#define TM_CHANDLE TM(DT_CHANDLE)
#define TM_QUEUE (TM(DT_SEMAPHORE) | TM(DT_MAILBOX) | TM(DT_PROCESS) \
                  | TM_CHANDLE)
#define TM_STRICT (TM_STRUCT | TM_UNION | TM_CLASS | TM_QUEUE)
#define TM_STRING TM(DT_STRING)

static void vlog_check_decls(vlog_node_t v);
static void vlog_check_stmts(vlog_node_t v);
static void vlog_check_func_fork_cb(vlog_node_t v, void *context);
static bool vlog_check_named_event(vlog_node_t v);
static void vlog_check_no_fork(vlog_node_t v, const char *where);
static void vlog_check_no_timing(vlog_node_t v, const char *where,
                                 bool func);
static void vlog_check_ranges(vlog_node_t v);
static type_mask_t vlog_check_expr(vlog_node_t v);
static void vlog_check_no_inc_dec(vlog_node_t v);
static type_mask_t vlog_check_string_method(vlog_node_t v);
static type_mask_t vlog_check_mod_ref(vlog_node_t v);
static type_mask_t vlog_check_ref(vlog_node_t v);
static type_mask_t vlog_check_expr_or_array(vlog_node_t v);
static type_mask_t vlog_check_array_method(vlog_node_t v, bool is_stmt);
static void vlog_check_inside_operand(vlog_node_t v, bool is_string,
                                      bool is_item);
static void vlog_check_inside_items(vlog_node_t v, bool is_string);
static void vlog_no_virtual_cb(vlog_node_t v, void *context);
static bool vlog_is_unbound(vlog_node_t v);
static bool vlog_check_no_stream(vlog_node_t v);

static void name_for_diag(diag_t *d, vlog_node_t v, const char *alt)
{
   switch (vlog_kind(v)) {
   case V_REF:
      diag_printf(d, "%pQ", vlog_ident(v));
      break;
   default:
      diag_printf(d, "%s", alt);
      break;
   }
}

static type_mask_t get_type_mask(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_DATA_TYPE:
      if (is_dependent_type(v))
         return TM_ERROR;   // Checked when the type is known
      else if (vlog_has_type(v) && vlog_unpacked_dims(v) == vlog_ranges(v))
         return get_type_mask(vlog_type(v));   // Mask of the elements
      return TM(vlog_subkind(v));
   case V_STRUCT_DECL:
      return (vlog_flags(v) & VLOG_F_PACKED) ? TM_INTEGRAL : TM_STRUCT;
   case V_UNION_DECL:
      return (vlog_flags(v) & VLOG_F_PACKED) ? TM_INTEGRAL : TM_UNION;
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return TM_CLASS;
   case V_ENUM_DECL:
      return TM_ENUM;
   case V_ENUM_NAME:
      return TM_ENUM | TM_CONST;
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_GENVAR_DECL:
      {
         type_mask_t mask = get_type_mask(vlog_type(v));
         if (mask == TM_ERROR)
            return TM_ERROR;

         // Without a type this is the same as the literal
         if (vlog_kind(v) != V_GENVAR_DECL && is_implicit_data_type(vlog_type(v))
             && vlog_ranges(vlog_type(v)) == 0 && vlog_has_value(v)
             && vlog_kind(vlog_value(v)) == V_STRING)
            mask |= TM_STRING;

         return mask | TM_CONST;
      }
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_LOCAL_DECL:
      return get_type_mask(vlog_type(v));
   case V_TYPE_DECL:
      if (is_dependent_type(v))
         return TM_ERROR;
      return get_type_mask(vlog_type(v));
   case V_SPECPARAM:
      {
         // A specparam has the type of its value
         vlog_node_t value = vlog_value(v);
         if (vlog_kind(value) == V_MIN_TYP_MAX)
            value = vlog_value(value);

         if (vlog_kind(value) == V_REAL)
            return TM_REAL | TM_CONST;
         else
            return TM_INTEGRAL | TM_CONST;
      }
   case V_MOD_INST:
   case V_GATE_INST:
   case V_INTERFACE_PORT:
      return TM_ERROR;   // Not a value
   default:
      CANNOT_HANDLE(v);
   }
}

static const char *type_mask_str(type_mask_t tm)
{
   switch (tm & ~(TM_CONST)) {
   case TM_STRING: return "string";
   case TM(DT_LOGIC) | TM_STRING: return "string literal";
   case TM(DT_LOGIC): return "logic";
   case TM(DT_BIT): return "bit";
   case TM(DT_BYTE): return "byte";
   case TM(DT_INT): return "int";
   case TM(DT_SHORTINT): return "shortint";
   case TM(DT_REAL): return "real";
   case TM(DT_SHORTREAL): return "shortreal";
   case TM(DT_TIME): return "time";
   case TM_REAL: return "real";
   case TM_CLASS: return "class";
   case TM_STRUCT: return "struct";
   case TM_UNION: return "union";
   case TM_ENUM: return "enum";
   case TM(DT_EVENT): return "event";
   case TM(DT_SEMAPHORE): return "semaphore";
   case TM(DT_MAILBOX): return "mailbox";
   case TM(DT_PROCESS): return "process";
   case TM_CHANDLE: return "chandle";
   default: return (tm & TM_INTEGRAL) ? "integral" : "unknown";
   }
}

static bool vlog_check_not_const(vlog_node_t decl, vlog_node_t where)
{
   if (!(vlog_flags(decl) & VLOG_F_CONST))
      return true;

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(where));
   diag_printf(d, "cannot assign to constant %pQ", vlog_ident(where));
   diag_hint(d, vlog_loc(decl), "declared here");
   diag_emit(d);
   return false;
}

static bool vlog_is_heap_object(vlog_node_t v)
{
   // True for a dynamic array, a class handle and the members of a class.
   // These have no nets so nothing can wait for a change of the value.

   if (vlog_kind(v) != V_REF || !vlog_has_ref(v))
      return false;

   vlog_node_t d = vlog_ref(v);
   switch (vlog_kind(d)) {
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
      return (vlog_has_handles(d) && vlog_kind(d) != V_TF_PORT_DECL)
         || vlog_has_objects(d);
   default:
      return false;
   }
}

static void watch_array_cb(vlog_node_t v, void *context)
{
   if (vlog_is_heap_object(v))
      vlog_watch_array(v);
}

static void heap_object_wait_cb(vlog_node_t v, void *context)
{
   if (vlog_is_heap_object(v) && !vlog_watch_array(v))
      error_at(vlog_loc(v), "sorry, %s for a change of a dynamic array or an "
               "object of a class is not supported", (const char *)context);
}

static void vlog_check_no_heap_objects(vlog_node_t v, const char *what)
{
   vlog_visit_only(v, heap_object_wait_cb, (void *)what, V_REF);
}

static void vlog_check_modport_lvalue(vlog_node_t v)
{
   // An input of a modport cannot be the target of an assignment

   vlog_node_t type = vlog_value_type(vlog_value(v)), modport;
   if (!vlog_is_virtual_type(type))
      return;

   vlog_node_t entry = vlog_modport_entry(type, vlog_ident(v), &modport);
   if (entry == NULL || vlog_kind(entry) != V_PORT_DECL
       || vlog_subkind(entry) != V_PORT_INPUT)
      return;

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
   diag_printf(d, "%pQ cannot be assigned as it is an input of modport %pQ",
               vlog_ident(v), vlog_ident(modport));
   diag_hint(d, vlog_loc(entry), "input of the modport");
   diag_hint(d, vlog_loc(v), "assigned here");
   diag_emit(d);
}

static void vlog_check_variable_lvalue(vlog_node_t v, vlog_node_t where)
{
   switch (vlog_kind(v)) {
   case V_VAR_DECL:
   case V_LOCAL_DECL:
      vlog_check_not_const(v, where);
      return;
   case V_FUNC_DECL:
   case V_STRUCT_DECL:
   case V_ENUM_DECL:
   case V_UNION_DECL:
   case V_GENVAR_DECL:
      return;
   case V_TF_PORT_DECL:
      if (vlog_subkind(v) == V_PORT_CONST_REF) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(where));
         diag_printf(d, "cannot assign to constant %pQ", vlog_ident(v));
         diag_hint(d, vlog_loc(v), "declared here");
         diag_emit(d);
      }
      return;
   case V_REF:
      if (vlog_has_ref(v))
         vlog_check_variable_lvalue(vlog_ref(v), v);
      return;
   case V_BIT_SELECT:
      if (vlog_is_string_char(v)) {
         error_at(vlog_loc(v), "sorry, a character of a string can only be "
                  "the target of a blocking assignment");
         return;
      }
      vlog_check_variable_lvalue(vlog_value(v), v);
      return;
   case V_PART_SELECT:
      if (vlog_is_dynamic(v)) {
         error_at(vlog_loc(v), "a slice of a dynamic array or queue cannot be "
                  "the target of an assignment");
         return;
      }
      // Fall-through
   case V_MEMBER_REF:
      {
         // A constant handle can be used to change the object
         vlog_node_t type = vlog_value_type(vlog_value(v));
         if (type == NULL || vlog_kind(type) != V_CLASS_DECL)
            vlog_check_variable_lvalue(vlog_value(v), v);
      }
      return;
   case V_CONCAT:
   case V_STREAM:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t p = vlog_param(v, i);
            if (vlog_is_string(p))
               error_at(vlog_loc(p), "a string cannot be part of the target "
                        "of an assignment");
            else
               vlog_check_variable_lvalue(p, p);
         }
      }
      return;
   case V_PORT_DECL:
      if (vlog_has_ref(v)) {
         vlog_check_variable_lvalue(vlog_ref(v), where);
         return;
      }
      else if (!is_implicit_data_type(vlog_type(v))
               && (vlog_subkind(v) == V_PORT_OUTPUT
                   || !is_net_data_type(vlog_type(v))))
         return;
      break;
   case V_HIER_REF:
      if (vlog_is_instance_value(v)) {
         error_at(vlog_loc(v), "%pQ is an instance and cannot be the target "
                  "of an assignment", vlog_ident(vlog_value(v)));
         return;
      }
      else if (!vlog_is_virtual_ref(v))
         return;   // Cannot check now

      vlog_check_modport_lvalue(v);
      vlog_check_variable_lvalue(vlog_ref(v), v);
      return;
   default:
      break;
   }

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(where));
   name_for_diag(d, where, "target");
   diag_printf(d, " cannot be assigned in a procedural block");
   diag_emit(d);
}

static bool vlog_has_variable(vlog_node_t v)
{
   // True if the value certainly depends on a variable or net, which is not
   // so for an argument of a system function such as $bits

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v))
         return false;
      else {
         const vlog_kind_t kind = vlog_kind(vlog_ref(v));
         return kind == V_VAR_DECL || kind == V_NET_DECL
            || kind == V_PORT_DECL;
      }
   case V_BINARY:
      return vlog_has_variable(vlog_left(v))
         || vlog_has_variable(vlog_right(v));
   case V_UNARY:
   case V_MEMBER_REF:
   case V_PART_SELECT:
      return vlog_has_variable(vlog_value(v));
   case V_BIT_SELECT:
      if (vlog_has_variable(vlog_value(v)))
         return true;
      // Fall-through
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (vlog_has_variable(vlog_param(v, i)))
               return true;
         }

         return false;
      }
   default:
      return false;
   }
}

static void vlog_check_net_select(vlog_node_t v)
{
   // See 1800-2023 section 10.3.2.  The selected element is driven so this
   // is only a warning.

   if (!vlog_is_net(v))
      return;

   bool found = false;
   if (vlog_kind(v) == V_PART_SELECT)
      found = vlog_has_variable(vlog_left(v));
   else {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams && !found; i++)
         found = vlog_has_variable(vlog_param(v, i));
   }

   if (found)
      rule_at(vlog_loc(v), "the index of a net which is the target of a "
              "continuous assignment should be constant");
}

static void vlog_check_net_lvalue(vlog_node_t v, vlog_node_t where)
{
   switch (vlog_kind(v)) {
   case V_VAR_DECL:
      vlog_check_not_const(v, where);
      return;
   case V_NET_DECL:
      return;
   case V_PORT_DECL:
      if (vlog_has_ref(v)) {
         vlog_check_net_lvalue(vlog_ref(v), where);
         return;
      }
      else if (vlog_subkind(v) != V_PORT_INPUT)
         return;
      else
         break;
   case V_REF:
      if (vlog_is_heap_object(v))
         break;
      vlog_check_net_lvalue(vlog_ref(v), v);
      return;
   case V_HIER_REF:
      return;   // Target is resolved during elaboration
   case V_BIT_SELECT:
   case V_PART_SELECT:
      vlog_check_net_select(v);
      // Fall-through
   case V_MEMBER_REF:
      vlog_check_net_lvalue(vlog_value(v), v);
      return;
   case V_CONCAT:
   case V_STREAM:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t p = vlog_param(v, i);
            vlog_check_net_lvalue(p, p);
         }
      }
      return;
   default:
      break;
   }

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(where));
   name_for_diag(d, where, "target");
   diag_printf(d, " cannot be driven by continuous assignment");
   diag_emit(d);
}

static void vlog_check_array_types(vlog_node_t left, vlog_node_t right,
                                   const loc_t *loc);
static bool vlog_is_two_state(vlog_node_t dt);

static bool only_string(type_mask_t mask)
{
   // True for a value with the string type.  A string literal is also a
   // vector so can be used with both.
   return (mask & TM_STRING) && !(mask & TM_INTEGRAL);
}

static bool vlog_is_unbound(vlog_node_t v)
{
   // True if the type of an object in another instance is only known after
   // elaboration

   switch (vlog_kind(v)) {
   case V_HIER_REF:
      return !vlog_has_ref(v);
   case V_BIT_SELECT:
   case V_MEMBER_REF:
      return vlog_is_unbound(vlog_value(v));
   default:
      return false;
   }
}

static void vlog_check_dynamic_types(vlog_node_t left, vlog_node_t right)
{
   // A dynamic array or a queue can be used where the other one is and with
   // an array of fixed size if the elements have equivalent types

   const bool is_array[2] = {
      vlog_is_dynamic(left) || vlog_is_array(left),
      vlog_is_dynamic(right) || vlog_is_array(right),
   };

   if (vlog_is_unbound(left) || vlog_is_unbound(right))
      return;
   else if (vlog_kind(right) == V_STREAM || vlog_kind(left) == V_STREAM) {
      error_at(vlog_loc(right), "sorry, streaming concatenations are not "
               "supported with dynamic arrays");
      return;
   }
   else if (!is_array[0] || !is_array[1]) {
      error_at(vlog_loc(right), "a dynamic array is not compatible with a "
               "value which is not an array");
      return;
   }

   vlog_node_t lkey = vlog_assoc_dim(left), rkey = vlog_assoc_dim(right);
   if (lkey != NULL || rkey != NULL) {
      if (lkey == NULL || rkey == NULL) {
         error_at(vlog_loc(right), "an associative array is not compatible "
                  "with an array of another kind");
         return;
      }
      else if (!vlog_same_keys(lkey, rkey)) {
         error_at(vlog_loc(right), "the associative arrays have indexes of "
                  "different types");
         return;
      }
   }

   vlog_node_t lelem = vlog_element_type(vlog_value_type(left), 0);
   vlog_node_t relem = vlog_element_type(vlog_value_type(right), 0);

   if (lelem == NULL || relem == NULL || is_dependent_type(lelem)
       || is_dependent_type(relem))
      return;

   if (vlog_has_dynamic_dims(lelem) || vlog_has_dynamic_dims(relem)) {
      if (!vlog_is_dynamic(lelem) || !vlog_is_dynamic(relem)
          || vlog_subkind(vlog_shape_dim(vlog_shape_of(lelem), 0))
             != vlog_subkind(vlog_shape_dim(vlog_shape_of(relem), 0)))
         error_at(vlog_loc(right), "the elements of the arrays have "
                  "different types");
      else
         vlog_check_dynamic_types(lelem, relem);
      return;
   }
   else if (vlog_is_array(lelem) || vlog_is_array(relem)) {
      vlog_check_array_types(lelem, relem, vlog_loc(right));
      return;
   }

   const type_mask_t lmask = get_type_mask(lelem);
   const type_mask_t rmask = get_type_mask(relem);

   if (vlog_is_virtual_type(lelem) && vlog_is_virtual_type(relem)
       && vlog_virtual_match(lelem, relem))
      ;
   else if (((lmask | rmask) & TM_STRICT) || only_string(lmask)
       || only_string(rmask) || ((lmask | rmask) & TM_REAL)) {
      if (lmask != rmask
          || ((lmask & TM_STRICT)
              && !vlog_same_declaration(vlog_get_type(lelem),
                                        vlog_get_type(relem))))
         error_at(vlog_loc(right), "the elements of the arrays have "
                  "different types");
   }
}

static vlog_node_t vlog_enum_type(vlog_node_t v)
{
   // The enumerated type of a declaration, an object or the element of an
   // array or NULL

   int nindex = 0;
   if (vlog_kind(v) == V_BIT_SELECT) {
      nindex = vlog_params(v);
      v = vlog_value(v);
   }

   switch (vlog_kind(v)) {
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
   case V_USER_FCALL:
      if (!vlog_has_ref(v))
         return NULL;
      v = vlog_ref(v);
      break;
   default:
      break;
   }

   switch (vlog_kind(v)) {
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
      if (vlog_ranges(v) != nindex)
         return NULL;
      break;
   case V_FUNC_DECL:
      if (!vlog_has_type(v) || nindex != 0)
         return NULL;
      break;
   case V_ENUM_NAME:
      return vlog_type(v);
   default:
      return NULL;
   }

   vlog_node_t dt = vlog_type(v);
   while (vlog_kind(dt) == V_TYPE_DECL && vlog_ranges(dt) == 0)
      dt = vlog_type(dt);

   return vlog_kind(dt) == V_ENUM_DECL ? dt : NULL;
}

static bool vlog_is_plain_integer(vlog_node_t v)
{
   // True if the value certainly has an integer type without a name

   int nindex = 0;
   if (vlog_kind(v) == V_BIT_SELECT) {
      nindex = vlog_params(v);
      v = vlog_value(v);
   }

   if ((vlog_kind(v) != V_REF && vlog_kind(v) != V_MEMBER_REF)
       || !vlog_has_ref(v))
      return false;

   vlog_node_t d = vlog_ref(v);
   switch (vlog_kind(d)) {
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
      break;
   default:
      return false;
   }

   vlog_node_t dt = vlog_type(d);
   if (vlog_ranges(d) != nindex || vlog_kind(dt) != V_DATA_TYPE
       || vlog_has_type(dt) || vlog_has_unpacked_dims(dt))
      return false;

   return (get_type_mask(dt) & TM_INTEGRAL)
      && !(get_type_mask(dt) & (TM_STRING | TM_REAL));
}

static void vlog_check_enum_value(vlog_node_t target, vlog_node_t value)
{
   // See 1800-2023 section 6.19.3.  This is only a warning as many
   // programs do without the cast.

   const char *what = "an integer value";

   switch (vlog_kind(value)) {
   case V_NUMBER:
      break;
   case V_BINARY:
      switch (vlog_subkind(value)) {
      case V_BINARY_PLUS:
      case V_BINARY_MINUS:
      case V_BINARY_TIMES:
      case V_BINARY_DIVIDE:
      case V_BINARY_MOD:
         break;
      default:
         return;
      }
      break;
   case V_REF:
   case V_MEMBER_REF:
   case V_BIT_SELECT:
      {
         vlog_node_t vtype = vlog_enum_type(value);
         if (vtype == NULL) {
            if (!vlog_is_plain_integer(value))
               return;
         }
         else if (vtype == vlog_enum_type(target))
            return;
         else
            what = "a value of another enumerated type";
      }
      break;
   case V_USER_FCALL:
      {
         if (!vlog_has_ref(value) || vlog_kind(vlog_ref(value)) != V_FUNC_DECL
             || !vlog_has_type(vlog_ref(value)))
            return;

         vlog_node_t dt = vlog_type(vlog_ref(value));
         vlog_node_t vtype = vlog_enum_type(value);
         if (vtype == NULL && vlog_kind(dt) != V_DATA_TYPE)
            return;
         else if (vtype != NULL && vtype == vlog_enum_type(target))
            return;

         what = vtype == NULL ? "an integer value"
            : "a value of another enumerated type";
      }
      break;
   default:
      return;
   }

   if (vlog_enum_type(target) == NULL)
      return;

   while (vlog_kind(target) == V_BIT_SELECT)
      target = vlog_value(target);

   rule_at(vlog_loc(value), "%s should have a cast to be %s %pQ which has an "
           "enumerated type", what, vlog_kind(target) == V_FUNC_DECL
           ? "the result of" : "assigned to", vlog_ident(target));
}

void vlog_check_enum_port(vlog_node_t port, vlog_node_t value, const loc_t *loc)
{
   // An output port drives a variable with enumerated type, see 1800-2023
   // section 23.3.3

   vlog_node_t to = vlog_enum_type(value);
   if (to == NULL)
      return;

   vlog_node_t dt = vlog_type(port);
   while (vlog_kind(dt) == V_TYPE_DECL && vlog_ranges(dt) == 0)
      dt = vlog_type(dt);

   if (vlog_ranges(port) > 0 || vlog_same_declaration(dt, to))
      return;
   else if (vlog_kind(dt) != V_ENUM_DECL && vlog_kind(dt) != V_DATA_TYPE)
      return;

   diag_t *d = rule_diag(loc);
   diag_printf(d, "output port %pQ does not have the enumerated type of the "
               "variable which is connected to it", vlog_ident(port));
   diag_hint(d, vlog_loc(port), "%pQ declared here", vlog_ident(port));
   diag_hint(d, loc, "connection of %pQ", vlog_ident(port));
   diag_emit(d);
}

static void vlog_set_null_type(vlog_node_t v, vlog_node_t target)
{
   // Null in both branches of a conditional expression

   if (vlog_kind(v) == V_COND_EXPR) {
      vlog_set_null_type(vlog_left(v), target);
      vlog_set_null_type(vlog_right(v), target);
   }
   else if (vlog_kind(v) == V_NULL && !vlog_has_type(v))
      vlog_set_type(v, vlog_get_type(target));
}

static void vlog_bind_instance(vlog_node_t v, vlog_node_t type)
{
   // The name of an instance is assigned to a virtual interface: this is
   // checked with the type during elaboration

   switch (vlog_kind(v)) {
   case V_COND_EXPR:
      vlog_bind_instance(vlog_left(v), type);
      vlog_bind_instance(vlog_right(v), type);
      break;
   case V_HIER_REF:
      if (vlog_is_instance_value(v))
         vlog_set_type(vlog_ref(v), type);
      else if (!vlog_has_ref(v)) {
         // May also be a variable in another instance
         vlog_node_t d = vlog_new(V_VAR_DECL);
         vlog_set_loc(d, vlog_loc(v));
         vlog_set_ident(d, vlog_instance_value_name());
         vlog_set_type(d, type);
         vlog_set_flags(d, VLOG_F_CONST);

         vlog_set_ref(v, d);
      }
      break;
   default:
      break;
   }
}

static bool vlog_is_null(vlog_node_t v)
{
   if (vlog_kind(v) == V_COND_EXPR)
      return vlog_is_null(vlog_left(v)) && vlog_is_null(vlog_right(v));
   else
      return vlog_kind(v) == V_NULL;
}

static bool vlog_bind_unbound(vlog_node_t v, vlog_node_t type)
{
   // The name of an object in another instance which is not known until
   // elaboration is used with a virtual interface of this type

   if (vlog_kind(v) != V_HIER_REF || vlog_has_ref(v)
       || !vlog_is_virtual_type(type))
      return false;
   else if (!vlog_has_ref(type))
      error_at(vlog_loc(v), "sorry, the interface must be analysed before "
               "%pQ is used here", vlog_ident(v));
   else
      vlog_bind_instance(v, type);

   return true;
}

static void vlog_check_virtual_types(vlog_node_t left, vlog_node_t right)
{
   // See 1800-2023 section 25.9

   vlog_node_t ltype = vlog_value_type(left), rtype = vlog_value_type(right);
   if (!vlog_is_virtual_type(ltype)) {
      vlog_node_t tmp = left;
      left = right, right = tmp;

      tmp = ltype;
      ltype = rtype, rtype = tmp;
   }

   if (!vlog_is_virtual_type(rtype)) {
      if (rtype != NULL && vlog_kind(rtype) == V_CLASS_DECL)
         error_at(vlog_loc(right), "an object of class %pQ is not compatible "
                  "with a virtual interface", vlog_ident(rtype));
      return;
   }
   else if (!vlog_has_ref(ltype))
      return;   // Was an earlier error

   ident_t lport = vlog_has_ident2(ltype) ? vlog_ident2(ltype) : NULL;
   ident_t rport = vlog_has_ident2(rtype) ? vlog_ident2(rtype) : NULL;

   vlog_node_t param = NULL;
   if (vlog_has_ref(rtype) && vlog_ident(ltype) != vlog_ident(rtype))
      error_at(vlog_loc(right), "interface %pQ is not compatible with virtual "
               "interface %pQ", vlog_ident2(vlog_ref(rtype)),
               vlog_ident2(vlog_ref(ltype)));
   else if (!vlog_same_interface(ltype, rtype, &param))
      error_at(vlog_loc(right), "value is not compatible with the target as "
               "parameter %pQ of interface %pQ is different",
               vlog_ident(param), vlog_ident2(vlog_ref(ltype)));
   else if (rport != NULL && lport != NULL && rport != lport)
      error_at(vlog_loc(right), "modport %pQ is not compatible with modport "
               "%pQ of interface %pQ", rport, lport,
               vlog_ident2(vlog_ref(ltype)));
   else if (rport != NULL && lport == NULL)
      rule_at(vlog_loc(right), "a virtual interface with modport %pQ is used "
              "as one without a modport", rport);

   if (vlog_has_ref(ltype))
      vlog_bind_instance(right, ltype);
   if (vlog_has_ref(rtype))
      vlog_bind_instance(left, rtype);
}

static const char *vlog_type_str(vlog_node_t v, type_mask_t mask)
{
   if ((mask & TM_CLASS) && vlog_is_virtual_type(vlog_value_type(v)))
      return "virtual interface";
   else
      return type_mask_str(mask);
}

static void vlog_check_same_type(vlog_node_t left, type_mask_t lmask,
                                 vlog_node_t right, type_mask_t rmask)
{
   if ((lmask & TM_CLASS) && lmask != TM_ERROR
       && vlog_bind_unbound(right, vlog_value_type(left)))
      return;
   else if ((rmask & TM_CLASS) && rmask != TM_ERROR
            && vlog_bind_unbound(left, vlog_value_type(right)))
      return;

   if (lmask == TM_ERROR || rmask == TM_ERROR)
      return;   // Suppress cascading errors
   else if (vlog_kind(left) == V_NULL && vlog_kind(right) == V_NULL)
      return;   // The type is not known
   else if (vlog_is_dynamic(left) || vlog_is_dynamic(right))
      vlog_check_dynamic_types(left, right);
   else if (vlog_kind(left) == V_STREAM || vlog_kind(right) == V_STREAM)
      return;   // Only the number of bits must match
   else if (vlog_is_array(left) || vlog_is_array(right))
      vlog_check_array_types(left, right, vlog_loc(right));
   else if ((only_string(lmask) && !(rmask & TM_STRING))
            || (only_string(rmask) && !(lmask & TM_STRING))) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(right));
      diag_printf(d, "value of type '%s' is not compatible with '%s'",
                  type_mask_str(rmask), type_mask_str(lmask));
      diag_hint(d, vlog_loc(right), "use a cast to convert it");
      diag_emit(d);
   }
   else if (((lmask | rmask) & TM_STRICT) == 0)
      return;   // Convertible
   else if (vlog_kind(right) == V_NULL && (lmask & TM_QUEUE))
      vlog_set_type(right, vlog_get_type(left));
   else if ((lmask & rmask & TM_QUEUE) != 0) {
      if (!vlog_type_match(left, right))
         error_at(vlog_loc(right), "value is not compatible with the target "
                  "as they are mailboxes for different types");
   }
   else if (lmask & rmask & TM_CLASS & ~TM_CONST) {
      // An object of a class can be used for any class it extends, see
      // 1800-2023 section 8.16
      vlog_node_t ltype = vlog_value_type(left);
      vlog_node_t rtype = vlog_value_type(right);

      if (vlog_kind(left) == V_NULL)
         vlog_set_type(left, vlog_get_type(right));
      else if (vlog_kind(right) == V_NULL)
         vlog_set_type(right, vlog_get_type(left));
      else if (rtype == NULL && vlog_kind(right) == V_COND_EXPR)
         vlog_set_null_type(right, left);
      else if (vlog_is_virtual_type(ltype) || vlog_is_virtual_type(rtype))
         vlog_check_virtual_types(left, right);
      else if (ltype == NULL || rtype == NULL
               || vlog_kind(ltype) != V_CLASS_DECL
               || vlog_kind(rtype) != V_CLASS_DECL
               || vlog_is_derived(rtype, ltype))
         ;
      else {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(right));
         diag_printf(d, "value of type %pQ is not compatible with %pQ",
                     vlog_ident(rtype), vlog_ident(ltype));
         if (vlog_is_derived(ltype, rtype))
            diag_hint(d, vlog_loc(right), "use $cast if the object may be of "
                      "class %pQ", vlog_ident(ltype));
         diag_emit(d);
      }
   }
   else if (lmask & rmask) {
      if (vlog_kind(left) == V_NULL)
         vlog_set_type(left, vlog_get_type(right));
      else if (vlog_kind(right) == V_NULL)
         vlog_set_type(right, vlog_get_type(left));
      else {
         vlog_node_t ltype = vlog_value_type(left);
         vlog_node_t rtype = vlog_value_type(right);

         if (ltype == NULL || rtype == NULL
             || vlog_same_declaration(ltype, rtype))
            ;
         else if (vlog_kind(ltype) == V_STRUCT_DECL
                  || vlog_kind(rtype) == V_STRUCT_DECL)
            error_at(vlog_loc(right), "value is not compatible with the "
                     "target as they are different structure types");
         else
            error_at(vlog_loc(right), "value of type %pQ is not compatible "
                     "with %pQ", vlog_ident(rtype), vlog_ident(ltype));
      }
   }
   else
      error_at(vlog_loc(right), "value of type '%s' is not compatible with "
               "'%s'", vlog_type_str(right, rmask), vlog_type_str(left, lmask));
}

static void vlog_param_ref_cb(vlog_node_t v, void *ctx)
{
   bool *found = ctx;

   if (!vlog_has_ref(v))
      return;

   switch (vlog_kind(vlog_ref(v))) {
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_GENVAR_DECL:
      *found = true;
      break;
   default:
      break;
   }
}

static unsigned vlog_fixed_size(vlog_node_t dim)
{
   // The size of a dimension or zero if this may be different in each
   // instance

   bool found = false;
   vlog_visit_only(dim, vlog_param_ref_cb, &found, V_REF);
   return found ? 0 : vlog_size(dim);
}

static void vlog_check_array_types(vlog_node_t left, vlog_node_t right,
                                   const loc_t *loc)
{
   // See 1800-2023 section 7.6 for the rules for assigning arrays

   const int ldims = vlog_unpacked_dims(left);
   const int rdims = vlog_unpacked_dims(right);

   if (vlog_kind(right) == V_HIER_REF && vlog_is_instance_value(right)) {
      error_at(loc, "sorry, an array of instances cannot be assigned as a "
               "whole");
      return;
   }
   else if (ldims == 0 || rdims == 0) {
      error_at(loc, "an unpacked array is not compatible with a value which "
               "is not an array");
      return;
   }
   else if (ldims != rdims) {
      error_at(loc, "array with %d unpacked dimension%s is not compatible "
               "with an array with %d", rdims, rdims > 1 ? "s" : "", ldims);
      return;
   }

   vlog_node_t ltype = vlog_value_type(left);
   vlog_node_t rtype = vlog_value_type(right);

   if (ltype == NULL || rtype == NULL || is_dependent_type(ltype)
       || is_dependent_type(rtype))
      return;

   for (int i = 0; i < ldims; i++) {
      const unsigned lsize = vlog_fixed_size(vlog_range(ltype, i));
      const unsigned rsize = vlog_fixed_size(vlog_range(rtype, i));

      if (lsize != 0 && rsize != 0 && lsize != rsize) {
         error_at(loc, "array with %u elements is not compatible with an "
                  "array with %u elements", rsize, lsize);
         return;
      }
   }

   vlog_node_t lelem = NULL, relem = NULL;
   if (vlog_has_type(ltype))
      lelem = vlog_get_type(vlog_type(ltype));
   if (vlog_has_type(rtype))
      relem = vlog_get_type(vlog_type(rtype));

   const type_mask_t lmask =
      lelem != NULL ? get_type_mask(lelem) : TM(vlog_subkind(ltype));
   const type_mask_t rmask =
      relem != NULL ? get_type_mask(relem) : TM(vlog_subkind(rtype));

   if (((lmask | rmask) & (TM_STRING | TM_REAL)) != 0) {
      if (lmask != rmask)
         error_at(loc, "the elements of the arrays have different types");
   }
   else if (((lmask | rmask) & ~TM_CONST & ~TM_INTEGRAL & ~TM_STRUCT) != 0)
      error_at(loc, "sorry, an unpacked array with elements of this type "
               "cannot be used as a whole here");
   else if (((lmask | rmask) & TM_STRUCT) != 0) {
      if (lelem == NULL || relem == NULL
          || !vlog_same_declaration(lelem, relem))
         error_at(loc, "the elements of the arrays have different types");
   }
   else if (lelem == NULL && relem == NULL) {
      unsigned lwidth = 1, rwidth = 1;

      const int lranges = vlog_ranges(ltype), rranges = vlog_ranges(rtype);
      for (int i = ldims; i < lranges; i++)
         lwidth *= vlog_fixed_size(vlog_range(ltype, i));
      for (int i = rdims; i < rranges; i++)
         rwidth *= vlog_fixed_size(vlog_range(rtype, i));

      if (lwidth != 0 && rwidth != 0 && lwidth != rwidth)
         error_at(loc, "array with elements of %u bits is not compatible "
                  "with an array with elements of %u bits", rwidth, lwidth);
      else if (vlog_is_two_state(ltype) != vlog_is_two_state(rtype))
         rule_at(loc, "the elements of the arrays should have equivalent types "
                 "but only one of them can have the values x and z");
   }
   else if (((lmask | rmask) & ~TM_CONST & ~TM_INTEGRAL) == 0
            && ((lelem != NULL && vlog_kind(lelem) == V_ENUM_DECL)
                || (relem != NULL && vlog_kind(relem) == V_ENUM_DECL))
            && lelem != relem)
      rule_at(loc, "the elements of the arrays should have the same type as "
              "one of them is an enumeration");
}

static void vlog_check_decls(vlog_node_t v)
{
   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++)
      vlog_check(vlog_decl(v, i));
}

static void vlog_check_stmts(vlog_node_t v)
{
   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++)
      vlog_check(vlog_stmt(v, i));
}

static void vlog_check_ranges(vlog_node_t v)
{
   const int nranges = vlog_ranges(v);
   for (int i = 0; i < nranges; i++)
      vlog_check(vlog_range(v, i));
}

static type_mask_t vlog_check_params(vlog_node_t v)
{
   type_mask_t mask = TM_CONST;
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      mask &= vlog_check_expr_or_array(vlog_param(v, i));
   return mask;
}

static void vlog_check_nbassign_ref(vlog_node_t v)
{
   // The argument may be an automatic variable

   switch (vlog_kind(v)) {
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            vlog_check_nbassign_ref(vlog_param(v, i));
      }
      break;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      vlog_check_nbassign_ref(vlog_value(v));
      break;
   case V_REF:
      if (vlog_has_ref(v) && vlog_is_ref_port(vlog_ref(v)))
         error_at(vlog_loc(v), "argument %pQ is passed by reference and "
                  "cannot be the target of a non-blocking assignment",
                  vlog_ident(v));
      else if (vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_TF_PORT_DECL)
         error_at(vlog_loc(v), "sorry, argument %pQ cannot be the target of "
                  "a non-blocking assignment", vlog_ident(v));
      else if (vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_LOCAL_DECL)
         error_at(vlog_loc(v), "automatic variable %pQ cannot be the target "
                  "of a non-blocking assignment", vlog_ident(v));
      else if (vlog_is_heap_object(v))
         error_at(vlog_loc(v), "a dynamic array, one of its elements or an "
                  "object of a class cannot be the target of a non-blocking "
                  "assignment");
      break;
   default:
      break;
   }
}

static void vlog_check_nbassign(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);
   type_mask_t lmask = vlog_check_expr_or_array(target);

   vlog_check_variable_lvalue(target, target);
   vlog_check_nbassign_ref(target);

   vlog_node_t value = vlog_value(v);
   type_mask_t rmask = vlog_check_expr_or_array(value);

   vlog_check_enum_value(target, value);
   vlog_check_same_type(target, lmask, value, rmask);
}

static void vlog_check_bassign(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v), value = vlog_value(v);

   if (vlog_is_string_update(value) && vlog_value(value) == target) {
      // Method called as a statement
      vlog_check_string_method(value);
      vlog_check_variable_lvalue(target, target);
      return;
   }

   type_mask_t lmask = vlog_check_expr_or_array(target);

   if (vlog_is_string_char(target))
      vlog_check_variable_lvalue(vlog_value(target), target);
   else
      vlog_check_variable_lvalue(target, target);

   type_mask_t rmask = vlog_check_expr_or_array(value);

   vlog_check_enum_value(target, value);
   vlog_check_same_type(target, lmask, value, rmask);
}

static void inc_dec_not_procedural_cb(vlog_node_t v, void *context)
{
   error_at(vlog_loc(v), "increment and decrement operators cannot be used "
            "outside a procedural statement");
}

static void assign_op_not_procedural_cb(vlog_node_t v, void *context)
{
   error_at(vlog_loc(v), "an assignment cannot be used as an expression "
            "outside a procedural statement");
}

static bool has_output_ports(vlog_node_t sub)
{
   const int nports = vlog_ports(sub);
   for (int i = 0; i < nports; i++) {
      switch (vlog_subkind(vlog_port(sub, i))) {
      case V_PORT_INPUT:
      case V_PORT_CONST_REF:
         break;
      default:
         return true;
      }
   }

   return false;
}

static void output_args_not_procedural_cb(vlog_node_t v, void *context)
{
   if (vlog_has_value(v) || !vlog_has_ref(v))
      return;

   vlog_node_t sub = vlog_ref(v);
   if (vlog_kind(sub) == V_FUNC_DECL && has_output_ports(sub))
      error_at(vlog_loc(v), "function %pQ with output arguments cannot be "
               "called outside a procedural statement", vlog_ident(v));
}

static void vlog_check_no_inc_dec(vlog_node_t v)
{
   vlog_visit_only(v, inc_dec_not_procedural_cb, NULL, V_PREFIX);
   vlog_visit_only(v, inc_dec_not_procedural_cb, NULL, V_POSTFIX);
   vlog_visit_only(v, assign_op_not_procedural_cb, NULL, V_OP_ASSIGN);
   vlog_visit_only(v, output_args_not_procedural_cb, NULL, V_USER_FCALL);
}

static void vlog_check_assign_op_target(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);
   if (vlog_is_string(target))
      error_at(vlog_loc(target), "a string cannot be the target of an "
               "assignment operator");
   else if (vlog_is_chandle(target))
      error_at(vlog_loc(target), "a chandle cannot be the target of an "
               "assignment operator");
   else if (vlog_enum_type(target) != NULL)
      rule_at(vlog_loc(v), "the result of the operation should have a cast to "
              "be assigned to %pQ which has an enumerated type",
              vlog_ident(target));
}

static void vlog_no_virtual_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 25.9

   if (vlog_is_virtual_ref(v))
      error_at(vlog_loc(v), "%pQ cannot be used in a continuous assignment as "
               "it is selected with a virtual interface", vlog_ident(v));
}

static void vlog_check_assign(vlog_node_t v)
{
   vlog_visit_only(v, vlog_no_virtual_cb, NULL, V_HIER_REF);

   vlog_node_t target = vlog_target(v);
   type_mask_t lmask = vlog_check_expr_or_array(target);

   vlog_check_net_lvalue(target, target);

   vlog_node_t value = vlog_value(v);
   type_mask_t rmask = vlog_check_expr_or_array(value);

   vlog_check_no_inc_dec(value);
   vlog_check_no_heap_objects(value, "a continuous assignment which waits");

   vlog_check_enum_value(target, value);
   vlog_check_same_type(target, lmask, value, rmask);

   if (lmask != TM_ERROR && (lmask & TM_CHANDLE))
      error_at(vlog_loc(target), "a chandle cannot be the target of a "
               "continuous assignment");
}

static void vlog_check_force(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v), value = vlog_value(v);
   type_mask_t lmask = vlog_check_expr_or_array(target);

   vlog_check_net_lvalue(target, target);

   type_mask_t rmask = vlog_check_expr_or_array(value);
   vlog_check_enum_value(target, value);
   vlog_check_same_type(target, lmask, value, rmask);
}

static void vlog_check_release(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);
   vlog_check_expr_or_array(target);
   vlog_check_net_lvalue(target, target);
}

static void vlog_check_type(vlog_node_t v)
{
   vlog_node_t type = vlog_type(v);

   switch (vlog_kind(type)) {
   case V_CLASS_DECL:
      return;   // Checked at original declaration
   case V_VIRTUAL_TYPE:
      if (vlog_kind(v) == V_PORT_DECL)
         error_at(vlog_loc(v), "port %pQ cannot have a virtual interface type",
                  vlog_ident(v));
      else if (vlog_kind(v) == V_NET_DECL)
         error_at(vlog_loc(v), "net %pQ cannot have a virtual interface type",
                  vlog_ident(v));
      return;
   default:
      break;
   }

   vlog_check(type);
}

static void vlog_check_consistent(vlog_node_t a, vlog_node_t b)
{
   vlog_node_t at = vlog_type(a);
   vlog_node_t bt = vlog_type(b);

   const int adims = vlog_unpacked_dims(a);
   const bool same_dims = adims == 0 || adims == vlog_unpacked_dims(b);

   if (at == bt && same_dims)
      return;

   const int aranges = vlog_ranges(at);
   if (!same_dims || aranges != vlog_ranges(bt)) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(b));
      diag_printf(d, "inconsistent dimensions for %pQ", vlog_ident(b));
      diag_hint(d, vlog_loc(a), "earlier declaration here");
      diag_emit(d);
      return;
   }

   for (int i = 0; i < aranges; i++) {
      vlog_node_t ar = vlog_range(at, i);
      vlog_node_t br = vlog_range(bt, i);

      vlog_node_t aleft = vlog_left(ar);
      vlog_node_t bleft = vlog_left(br);

      vlog_node_t aright = vlog_right(ar);
      vlog_node_t bright = vlog_right(br);

      if (vlog_kind(aleft) != V_NUMBER || vlog_kind(bleft) != V_NUMBER
          || vlog_kind(aright) != V_NUMBER || vlog_kind(bright) != V_NUMBER)
         continue;   // Values are not known before elaboration

      if (!vlog_equal_node(aleft, bleft) || !vlog_equal_node(aright, bright)) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(br));
         diag_printf(d, "inconsistent dimensions for %pQ", vlog_ident(b));
         diag_hint(d, vlog_loc(a), "earlier declaration here");
         diag_emit(d);
      }
   }
}

static void vlog_check_initial_value(vlog_node_t v)
{
   if (!vlog_has_value(v))
      return;

   vlog_node_t value = vlog_value(v);
   type_mask_t rmask = vlog_check_expr_or_array(value);

   vlog_check_enum_value(v, value);

   if (vlog_is_array(v) || vlog_is_array(value)
       || vlog_is_dynamic(v) || vlog_is_dynamic(value)
       || (get_type_mask(vlog_type(v)) & (TM_STRUCT | TM_QUEUE | TM_CLASS))
       || (rmask != TM_ERROR && (rmask & (TM_STRUCT | TM_QUEUE | TM_CLASS))))
      vlog_check_same_type(v, get_type_mask(vlog_type(v)), value, rmask);
}

static bool vlog_is_atom_type(vlog_node_t dt)
{
   switch (vlog_subkind(dt)) {
   case DT_INTEGER:
   case DT_TIME:
   case DT_INT:
   case DT_SHORTINT:
   case DT_LONGINT:
   case DT_BYTE:
      return true;
   default:
      return false;
   }
}

static void vlog_check_port_decl(vlog_node_t v)
{
   // The net of a port declared with a net type has the same location
   if (vlog_has_ref(v) && !loc_eq(vlog_loc(vlog_ref(v)), vlog_loc(v))) {
      vlog_node_t ref = vlog_ref(v);
      vlog_node_t type = vlog_type(v);

      // Both are signed if one of them is, see 1800-2023 section 23.2.2.1
      if (vlog_flags(type) & VLOG_F_SIGNED)
         vlog_set_flags(vlog_type(ref), VLOG_F_SIGNED);
      else if (is_implicit_data_type(type) && vlog_is_signed(ref))
         vlog_set_flags(type, VLOG_F_SIGNED);

      if (is_implicit_data_type(type) && vlog_ranges(type) == 0) {
         vlog_node_t rtype = vlog_type(ref);
         if (vlog_kind(rtype) == V_DATA_TYPE && vlog_ranges(rtype) > 0
             && (vlog_subkind(rtype) == DT_LOGIC
                 || vlog_subkind(rtype) == DT_BIT)) {
            diag_t *d = rule_diag(vlog_loc(ref));
            diag_printf(d, "the declaration of port %pQ does not have the "
                        "range which is given here", vlog_ident(v));
            diag_hint(d, vlog_loc(v), "declared as a scalar");
            diag_hint(d, NULL, "the port has the range of the second "
                      "declaration");
            diag_emit(d);
         }

         vlog_set_type(v, rtype);
      }
      else if (is_implicit_data_type(type)
               && vlog_kind(vlog_type(ref)) == V_DATA_TYPE
               && vlog_is_atom_type(vlog_type(ref)))
         // See 1800-2023 section 23.2.2.1
         rule_at(vlog_loc(ref), "port %pQ which was declared with a range "
                 "should not be declared again with an integer type",
                 vlog_ident(v));

      vlog_check_consistent(v, ref);

      if (!is_implicit_data_type(type) && type != vlog_type(ref)) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(ref));
         diag_printf(d, "completely declared port %pQ cannot be declared "
                     "again in a data type declaration", vlog_ident(v));
         diag_hint(d, vlog_loc(v), "port declaration contains a data type");
         diag_hint(d, vlog_loc(ref), "redeclared here");
         diag_emit(d);
      }
   }
   else {
      vlog_check_type(v);
      vlog_check_ranges(v);
   }

   if (vlog_kind(v) == V_TF_PORT_DECL
       && get_type_mask(vlog_type(v)) == TM(DT_EVENT))
      error_at(vlog_loc(v), "sorry, arguments with event type are not "
               "supported");
   else if (vlog_kind(v) == V_PORT_DECL
            && get_type_mask(vlog_type(v)) == TM_CHANDLE)
      error_at(vlog_loc(v), "port %pQ cannot have chandle type",
               vlog_ident(v));

   vlog_check_initial_value(v);

   // See 1800-2023 section 23.2.2.4
   if (vlog_kind(v) == V_PORT_DECL && vlog_has_value(v)) {
      if (vlog_subkind(v) == V_PORT_INOUT)
         rule_at(vlog_loc(v), "inout port %pQ should not have a default value",
                 vlog_ident(v));
      else if (vlog_subkind(v) == V_PORT_INPUT
               && vlog_has_variable(vlog_value(v)))
         error_at(vlog_loc(vlog_value(v)), "the default value of port %pQ must "
                 "be constant", vlog_ident(v));
   }
}

static bool vlog_is_class_type(vlog_node_t type)
{
   return type != NULL && vlog_kind(type) == V_CLASS_DECL;
}

static void vlog_check_net_decl(vlog_node_t v)
{
   vlog_check_type(v);

   if (get_type_mask(vlog_type(v)) == TM_STRING)
      error_at(vlog_loc(v), "net %pQ cannot have string type", vlog_ident(v));
   else if (vlog_is_real(v))
      error_at(vlog_loc(v), "net %pQ cannot have a real type", vlog_ident(v));
   else if (get_type_mask(vlog_type(v)) == TM_CHANDLE)
      error_at(vlog_loc(v), "net %pQ cannot have chandle type",
               vlog_ident(v));

   else if (vlog_is_class_type(vlog_get_type(v)))
      error_at(vlog_loc(v), "net %pQ cannot have a class type",
               vlog_ident(v));

   else if (vlog_is_two_state(vlog_type(v)))
      rule_at(vlog_loc(v), "net %pQ should have a data type with the values x "
              "and z", vlog_ident(v));   // See 1800-2023 section 6.7.1

   vlog_check_ranges(v);
   vlog_check_initial_value(v);

   if (vlog_has_value(v)) {
      vlog_visit_only(vlog_value(v), vlog_no_virtual_cb, NULL, V_HIER_REF);
      vlog_check_no_inc_dec(vlog_value(v));
      vlog_check_no_heap_objects(vlog_value(v),
                                 "a net declaration which waits");
   }
}

static void vlog_check_static_init(vlog_node_t v)
{
   // An explicit lifetime is required by 1800-2023 section 6.21

   if (vlog_is_static_init(v))
      rule_at(vlog_loc(v), "variable %pQ is only initialised once: declare it "
              "as static or automatic", vlog_ident(v));
   else
      rule_at(vlog_loc(v), "variable %pQ is initialised each time the block "
              "is entered: declare it as static or automatic",
              vlog_ident(v));
}

static void vlog_check_var_decl(vlog_node_t v)
{
   vlog_check_type(v);
   vlog_check_ranges(v);

   if (get_type_mask(vlog_type(v)) == TM(DT_EVENT) && vlog_has_value(v)) {
      error_at(vlog_loc(v), "sorry, assignments to named events are not "
               "supported");
      return;
   }

   if (vlog_has_value(v)) {
      vlog_check_initial_value(v);

      if (repeat_depth > 0 && vlog_kind(v) == V_LOCAL_DECL
          && !(vlog_flags(v) & (VLOG_F_AUTOMATIC | VLOG_F_CONST)))
         vlog_check_static_init(v);
   }
   else if (vlog_flags(v) & VLOG_F_CONST)
      error_at(vlog_loc(v), "constant %pQ must have an initial value",
               vlog_ident(v));
}

static void vlog_check_param_value(vlog_node_t v, vlog_node_t value,
                                   type_mask_t mask)
{
   vlog_node_t dt = vlog_type(v);
   if (is_data_type(value)
       || (is_implicit_data_type(dt) && vlog_ranges(dt) == 0))
      return;

   const type_mask_t pmask = get_type_mask(dt);
   if (only_string(pmask) || only_string(mask)
       || ((pmask | mask) & TM_CHANDLE))
      vlog_check_same_type(v, pmask, value, mask);
}

static void vlog_check_array_param(vlog_node_t v, vlog_node_t value)
{
   if (is_data_type(value)) {
      error_at(vlog_loc(value), "the value of array parameter %pQ cannot be "
               "a data type", vlog_ident(v));
      return;
   }

   if (vlog_kind(value) == V_CONCAT) {
      vlog_check_params(value);   // List of elements
      return;
   }

   type_mask_t mask = vlog_check_expr_or_array(value);
   if (mask == TM_ERROR)
      return;
   else if (!vlog_is_array(value)) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(value));
      diag_printf(d, "the value of array parameter %pQ must be an assignment "
                  "pattern or an array", vlog_ident(v));
      diag_hint(d, vlog_loc(v), "parameter declared here");
      diag_emit(d);
   }
   else if (!vlog_is_real(v) || !vlog_is_real(value))
      vlog_check_same_type(v, get_type_mask(vlog_type(v)), value, mask);
}

typedef struct {
   vlog_node_t  param;
   hset_t      *visited;
   bool         found;
} self_ref_t;

static void vlog_find_self_ref_cb(vlog_node_t v, void *context)
{
   self_ref_t *sr = context;
   if (!vlog_has_ref(v) || sr->found)
      return;

   vlog_node_t d = vlog_ref(v);
   if (d == sr->param)
      sr->found = true;
   else if (vlog_kind(d) == V_FUNC_DECL && !hset_contains(sr->visited, d)) {
      hset_insert(sr->visited, d);
      vlog_visit_only(d, vlog_find_self_ref_cb, sr, V_REF);
      vlog_visit_only(d, vlog_find_self_ref_cb, sr, V_USER_FCALL);
   }
}

static void vlog_check_self_ref(vlog_node_t v, vlog_node_t value)
{
   // The value would be evaluated again and again without an end

   self_ref_t sr = { .param = v, .visited = hset_new(16) };
   vlog_visit_only(value, vlog_find_self_ref_cb, &sr, V_REF);
   vlog_visit_only(value, vlog_find_self_ref_cb, &sr, V_USER_FCALL);
   hset_free(sr.visited);

   if (sr.found)
      error_at(vlog_loc(value), "the value of parameter %pQ depends on the "
               "parameter itself", vlog_ident(v));
}

static void vlog_check_param_decl(vlog_node_t v)
{
   if (vlog_has_value(v)) {
      vlog_node_t value = vlog_value(v);
      vlog_check_self_ref(v, value);
      if (vlog_ranges(v) > 0)
         vlog_check_array_param(v, value);
      else
         vlog_check_param_value(v, value, vlog_check_expr(value));
   }
}

static void vlog_check_genvar_decl(vlog_node_t v)
{
}

static void vlog_check_type_decl(vlog_node_t v)
{
   if (vlog_kind(vlog_type(v)) != V_CLASS_DECL)
      vlog_check(vlog_type(v));
   vlog_check_ranges(v);
}

static void vlog_check_data_type(vlog_node_t v)
{
   vlog_check_ranges(v);
}

static bool vlog_is_two_state(vlog_node_t dt)
{
   while (vlog_kind(dt) == V_TYPE_DECL)
      dt = vlog_type(dt);

   if (vlog_kind(dt) != V_DATA_TYPE || vlog_has_type(dt))
      return false;

   switch (vlog_subkind(dt)) {
   case DT_BIT:
   case DT_BYTE:
   case DT_SHORTINT:
   case DT_INT:
   case DT_LONGINT:
      return true;
   default:
      return false;
   }
}

static void vlog_find_unknown_cb(vlog_node_t v, void *context)
{
   bool *found = context;
   *found |= !number_is_defined(vlog_number(v));
}

static bool vlog_get_enum_value(vlog_node_t v, bool elaborated, int64_t *value)
{
   if (elaborated || vlog_kind(v) == V_NUMBER)
      return vlog_get_const(v, value);
   else if (vlog_kind(v) == V_UNARY && vlog_subkind(v) == V_UNARY_NEG
            && vlog_kind(vlog_value(v)) == V_NUMBER
            && vlog_get_const(vlog_value(v), value)) {
      *value = -*value;
      return true;
   }
   else
      return false;
}

static bool vlog_unknown_bits_fit(vlog_node_t v, unsigned width)
{
   // The bits which do not fit must be those of the extension

   if (vlog_kind(v) != V_NUMBER || number_is_defined(vlog_number(v)))
      return true;

   number_t n = vlog_number(v);
   const unsigned size = number_width(n);
   for (unsigned i = width; i < size; i++) {
      if (number_bit(n, i) != number_bit(n, width - 1))
         return false;
   }

   return true;
}

void vlog_check_enum_range(vlog_node_t v, bool elaborated)
{
   // Every value must fit in the base type, see 1800-2023 section 6.19.
   // The values of parameters are known only after elaboration.

   vlog_node_t base = vlog_type(v);
   if (vlog_kind(base) != V_DATA_TYPE)
      return;

   const int nranges = vlog_ranges(base);
   for (int i = 0; i < nranges; i++) {
      vlog_node_t r = vlog_range(base, i);
      if (!elaborated && (vlog_kind(vlog_left(r)) != V_NUMBER
                          || vlog_kind(vlog_right(r)) != V_NUMBER))
         return;
   }

   const unsigned width = MIN(vlog_bits(base), 64);
   if (width == 0 || width > 62)
      return;

   const int64_t limit = vlog_flags(base) & VLOG_F_SIGNED
      ? INT64_C(1) << (width - 1) : INT64_C(1) << width;

   ihash_t *values = ihash_new(16);   // Name for each value

   bool known = true;
   int64_t next = 0;
   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (vlog_has_value(d)) {
         vlog_node_t value = vlog_value(d);
         known = vlog_get_enum_value(value, elaborated, &next);
         if (!known) {
            if (!vlog_unknown_bits_fit(value, width)) {
               error_at(vlog_loc(value), "the value of enum name %pQ does not "
                        "fit in the %u bit%s of the base type", vlog_ident(d),
                        width, width == 1 ? "" : "s");
               break;
            }
            continue;
         }

         // A negative number is also used for the bit pattern of an
         // unsigned type
         if (next >= (INT64_C(1) << width)
             || next < -(INT64_C(1) << (width - 1))) {
            error_at(vlog_loc(value), "value %"PRIi64" of enum name %pQ does "
                     "not fit in the %u bit%s of the base type", next,
                     vlog_ident(d), width, width == 1 ? "" : "s");
            break;
         }
      }
      else if (known && next == limit) {
         error_at(vlog_loc(d), "enum name %pQ has no value as the value "
                  "before it is the largest of the base type with %u bit%s",
                  vlog_ident(d), width, width == 1 ? "" : "s");
         break;
      }

      if (known && next < 0 && !(vlog_flags(base) & VLOG_F_SIGNED))
         next += INT64_C(1) << width;

      if (known) {
         vlog_node_t prev = ihash_get(values, next);
         if (prev != NULL && elaborated && !vlog_seen_before(d)) {
            diag_t *diag = rule_diag(vlog_loc(d));
            diag_printf(diag, "enum name %pQ has the same value as %pQ",
                        vlog_ident(d), vlog_ident(prev));
            diag_hint(diag, vlog_loc(prev), "%pQ declared here",
                      vlog_ident(prev));
            diag_hint(diag, vlog_loc(d), "%pQ has value %"PRIi64,
                      vlog_ident(d), next);
            diag_emit(diag);
         }

         ihash_put(values, next, d);
         next++;
      }
   }

   ihash_free(values);
}

static void vlog_check_enum_decl(vlog_node_t v)
{
   vlog_check_decls(v);

   // See 1800-2023 section 6.19

   if (vlog_has_unpacked_dims(vlog_type(v))
       || vlog_has_dynamic_dims(vlog_type(v))) {
      error_at(vlog_loc(v), "the base type of an enumeration must be an "
               "integral type and not an array");
      return;
   }

   vlog_node_t base = vlog_get_type(vlog_type(v));
   if (base != NULL && !is_dependent_type(base)) {
      const vlog_kind_t kind = vlog_kind(base);
      if (kind == V_ENUM_DECL || kind == V_STRUCT_DECL || kind == V_UNION_DECL
          || kind == V_CLASS_DECL
          || (kind == V_DATA_TYPE
              && (vlog_ranges(base) > 1
                  || !(get_type_mask(base) & TM_INTEGRAL)))) {
         error_at(vlog_loc(v), "the base type of an enumeration must be an "
                  "integer type with at most one packed dimension");
         return;
      }
   }

   vlog_check_enum_range(v, false);

   const bool two_state = vlog_is_two_state(vlog_type(v));
   vlog_node_t unknown = NULL;

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (!vlog_has_value(d)) {
         if (unknown != NULL) {
            diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(d));
            diag_printf(diag, "enum name %pQ must have a value as the one "
                        "before has unknown bits", vlog_ident(d));
            diag_hint(diag, vlog_loc(unknown), "%pQ declared here",
                      vlog_ident(unknown));
            diag_emit(diag);
            break;
         }

         continue;
      }

      vlog_node_t value = vlog_value(d);
      bool found = false;
      if (vlog_kind(value) == V_NUMBER || vlog_kind(value) == V_CONCAT)
         vlog_visit_only(value, vlog_find_unknown_cb, &found, V_NUMBER);

      if (found && two_state)
         error_at(vlog_loc(value), "the value of enum name %pQ cannot have "
                  "unknown bits as the type is two-state", vlog_ident(d));

      unknown = found ? d : NULL;
   }
}

static void vlog_check_packed_member(vlog_node_t d, const char *what)
{
   // See 1800-2023 sections 7.2.1 and 7.3.1

   if (vlog_has_dynamic_dims(d) || vlog_has_dynamic_dims(vlog_type(d)))
      error_at(vlog_loc(d), "member %pQ of a packed %s cannot be a dynamic "
               "array or queue", vlog_ident(d), what);
   else if (vlog_is_real(d))
      error_at(vlog_loc(d), "member %pQ of a packed %s cannot have a real "
               "type", vlog_ident(d), what);
}

static void vlog_check_struct_decl(vlog_node_t v)
{
   if (vlog_flags(v) & VLOG_F_PACKED) {
      const int ndecls = vlog_decls(v);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(v, i);
         if (get_type_mask(vlog_type(d)) == TM_STRING)
            error_at(vlog_loc(d), "member %pQ of a packed structure cannot "
                     "have string type", vlog_ident(d));
         else if (get_type_mask(vlog_type(d)) == TM_CHANDLE)
            error_at(vlog_loc(d), "member %pQ of a packed structure cannot "
                     "have chandle type", vlog_ident(d));
         else
            vlog_check_packed_member(d, "structure");
         if (vlog_has_value(d))
            error_at(vlog_loc(vlog_value(d)), "member %pQ of a packed "
                     "structure cannot have an initial value", vlog_ident(d));
      }
   }

   vlog_check_decls(v);
}

static void vlog_check_union_decl(vlog_node_t v)
{
   vlog_check_decls(v);

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (vlog_flags(v) & VLOG_F_PACKED)
         vlog_check_packed_member(d, "union");
      if (vlog_is_virtual_type(vlog_get_type(vlog_type(d))))
         error_at(vlog_loc(d), "member %pQ of a union cannot be a virtual "
                  "interface", vlog_ident(d));
   }
}

static void vlog_const_calls_cb(vlog_node_t v, void *ctx)
{
   if (vlog_has_ref(v)) {
      vlog_node_t d = vlog_ref(v);
      switch (vlog_kind(d)) {
      case V_FUNC_DECL:
      case V_TASK_DECL:
         if (!(vlog_flags(d) & VLOG_F_CONST))
            vlog_clear_flags(ctx, VLOG_F_CONST);
         break;
      default:
         break;
      }
   }
}

typedef struct {
   vlog_node_t  subr;
   hset_t      *keys;
   hset_t      *statics;
} const_func_t;

static void vlog_static_decl_cb(vlog_node_t v, void *context)
{
   const_func_t *ctx = context;

   if (ctx->statics == NULL)
      ctx->statics = hset_new(4);

   hset_insert(ctx->statics, v);
}

static void vlog_pattern_keys_cb(vlog_node_t v, void *context)
{
   const_func_t *ctx = context;

   // The default item does not have a key
   if (vlog_has_left(v) && vlog_kind(vlog_left(v)) == V_REF) {
      if (ctx->keys == NULL)
         ctx->keys = hset_new(16);

      hset_insert(ctx->keys, vlog_left(v));
   }
}

static void vlog_const_func_cb(vlog_node_t v, void *context)
{
   const_func_t *ctx = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (ctx->keys != NULL && hset_contains(ctx->keys, v))
         break;   // Name of a member in an assignment pattern
      else {
         vlog_node_t decl = vlog_ref(v);
         switch (vlog_kind(decl)) {
         case V_PARAM_DECL:
         case V_LOCALPARAM:
         case V_GENVAR_DECL:
         case V_ENUM_NAME:
         case V_LOCAL_DECL:
         case V_FUNC_DECL:
         case V_TF_PORT_DECL:
         case V_TYPE_DECL:
            break;
         case V_VAR_DECL:
            // A static variable is initialised each time a constant
            // function is called, see 1800-2023 section 13.4.3
            if (ctx->statics != NULL && hset_contains(ctx->statics, decl)
                && get_type_mask(vlog_type(decl)) != TM(DT_EVENT))
               break;
            // Fall-through
         default:
            vlog_clear_flags(ctx->subr, VLOG_F_CONST);
            break;
         }
      }
      break;
   case V_USER_TCALL:
      if (!vlog_has_value(v) && vlog_kind(vlog_ref(v)) == V_TASK_DECL
          && vlog_kind(ctx->subr) == V_FUNC_DECL) {
         error_at(vlog_loc(v), "task %pQ cannot be called from a function",
                  vlog_ident(v));
         break;
      }
      // Fall-through
   case V_USER_FCALL:
      if (vlog_has_value(v) || !(vlog_flags(vlog_ref(v)) & VLOG_F_CONST))
         vlog_clear_flags(ctx->subr, VLOG_F_CONST);
      break;
   case V_HIER_REF:
   case V_DPI_CALL:
   case V_CLASS_NEW:
   case V_NBASSIGN:
   case V_FORK:   // See 1800-2023 section 13.4.3
      vlog_clear_flags(ctx->subr, VLOG_F_CONST);
      break;
   default:
      break;
   }
}

static bool vlog_uses_objects(vlog_node_t v)
{
   // The objects of a class do not exist before the simulation

   if (vlog_flags(v) & VLOG_F_METHOD)
      return true;
   else if (vlog_kind(v) == V_FUNC_DECL && vlog_has_objects(v))
      return true;

   const int nports = vlog_ports(v);
   for (int i = 0; i < nports; i++) {
      if (vlog_has_objects(vlog_port(v, i)))
         return true;
   }

   return false;
}

static void vlog_check_const_func(vlog_node_t v)
{
   if (vlog_uses_objects(v))
      vlog_clear_flags(v, VLOG_F_CONST);

   const_func_t ctx = { .subr = v };
   vlog_visit_only(v, vlog_pattern_keys_cb, &ctx, V_PATTERN_ITEM);
   if (vlog_kind(v) == V_FUNC_DECL)
      vlog_visit_only(v, vlog_static_decl_cb, &ctx, V_VAR_DECL);
   vlog_visit(v, vlog_const_func_cb, &ctx);

   if (ctx.keys != NULL)
      hset_free(ctx.keys);
   if (ctx.statics != NULL)
      hset_free(ctx.statics);
}

static void vlog_check_dpi_call(vlog_node_t v)
{
   // The types which have a representation in C, see 1800-2023 section
   // 35.5.6

   vlog_node_t decl = vlog_ref(v);
   dpi_type_t dt;

   if (vlog_kind(decl) == V_FUNC_DECL && vlog_has_type(decl)
       && !is_dependent_type(vlog_type(decl))) {
      vlog_node_t type = vlog_type(decl);
      const char *error = vlog_dpi_result(type, &dt);
      if (error != NULL)
         error_at(vlog_loc(v), "result of imported function %pQ cannot "
                  "have this type: %s", vlog_ident(decl), error);
   }

   const int nports = vlog_ports(decl);
   for (int i = 0; i < nports; i++) {
      vlog_node_t port = vlog_port(decl, i);
      if (is_dependent_type(vlog_type(port)))
         continue;   // Checked again during elaboration

      const char *error = vlog_dpi_type(vlog_type(port), &dt);
      if (error != NULL)
         error_at(vlog_loc(port), "argument %pQ of an imported function "
                  "cannot have this type: %s", vlog_ident(port), error);
   }
}

static void vlog_check_static_ref(vlog_node_t v)
{
   // See 1800-2023 section 13.5.2.  The argument works in the same way in
   // both cases.

   if (vlog_flags(v) & (VLOG_F_AUTOMATIC | VLOG_F_METHOD))
      return;

   const int nports = vlog_ports(v);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(v, i);
      if (vlog_is_ref_port(p)) {
         diag_t *d = rule_diag(vlog_loc(p));
         diag_printf(d, "%pQ should be declared automatic as argument %pQ is "
                     "passed by reference", vlog_ident(v), vlog_ident(p));
         diag_emit(d);
         break;
      }
   }
}

static void automatic_ref_cb(vlog_node_t v, void *context)
{
   if (!vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   const vlog_kind_t kind = vlog_kind(d);
   if (kind == V_TF_PORT_DECL
       || (kind == V_LOCAL_DECL && !(vlog_flags(d) & VLOG_F_STATIC)))
      error_at(vlog_loc(v), "automatic variable %pQ cannot be used in %s",
               vlog_ident(v), (const char *)context);
}

static void automatic_monitor_cb(vlog_node_t v, void *context)
{
   bool *found = context;
   if (!vlog_has_ref(v) || *found)
      return;

   vlog_node_t d = vlog_ref(v);
   const vlog_kind_t kind = vlog_kind(d);
   if (kind == V_TF_PORT_DECL
       || (kind == V_LOCAL_DECL && !(vlog_flags(d) & VLOG_F_STATIC))) {
      rule_at(vlog_loc(v), "automatic variable %pQ should not be used in the "
              "arguments of $monitor: later changes are not printed",
              vlog_ident(v));
      *found = true;
   }
}

static void automatic_strobe_cb(vlog_node_t v, void *context)
{
   bool *found = context;
   if (!vlog_has_ref(v) || *found)
      return;

   vlog_node_t d = vlog_ref(v);
   const vlog_kind_t kind = vlog_kind(d);
   if (kind == V_LOCAL_DECL && !(vlog_flags(d) & VLOG_F_STATIC)) {
      rule_at(vlog_loc(v), "automatic variable %pQ should not be used by a "
              "system task which prints at the end of the time step",
              vlog_ident(v));
      *found = true;
   }
}

static void automatic_systf_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 6.21.  The value of a later change is never
   // printed by $monitor.

   const char *name = istr(vlog_ident(v));
   const int nparams = vlog_params(v);
   if (strstr(name, "monitor") != NULL) {
      bool found = false;
      for (int i = 0; i < nparams; i++)
         vlog_visit_only(vlog_param(v, i), automatic_monitor_cb, &found, V_REF);
   }
   else if (strstr(name, "strobe") != NULL) {
      bool found = false;
      for (int i = 0; i < nparams; i++)
         vlog_visit_only(vlog_param(v, i), automatic_strobe_cb, &found, V_REF);
   }
}

static void automatic_assign_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 6.21

   switch (vlog_kind(v)) {
   case V_NBASSIGN:
      if (vlog_has_delay(v)
          && vlog_kind(vlog_delay(v)) == V_EVENT_CONTROL)
         vlog_visit_only(vlog_delay(v), automatic_ref_cb, "the event control "
                         "of a non-blocking assignment", V_REF);
      break;
   default:
      vlog_visit_only(v, automatic_ref_cb, "a procedural continuous "
                      "assignment", V_REF);
      break;
   }
}

static void vlog_check_automatic_refs(vlog_node_t v)
{
   // The value would be needed after the subroutine returns

   if (!(vlog_flags(v) & VLOG_F_AUTOMATIC))
      return;

   vlog_visit_only(v, automatic_assign_cb, NULL, V_ASSIGN);
   vlog_visit_only(v, automatic_assign_cb, NULL, V_DEASSIGN);
   vlog_visit_only(v, automatic_assign_cb, NULL, V_FORCE);
   vlog_visit_only(v, automatic_assign_cb, NULL, V_NBASSIGN);
   vlog_visit_only(v, automatic_systf_cb, NULL, V_SYS_TCALL);
}

static void vlog_check_func_decl(vlog_node_t v)
{
   if (!vlog_has_ident2(v))
      return;   // Let declaration in a package, checked where it is used

   vlog_check_static_ref(v);

   vlog_set_flags(v, VLOG_F_CONST);

   const int nports = vlog_ports(v);
   for (int i = 0; i < nports; i++)
      vlog_check(vlog_port(v, i));

   vlog_check_decls(v);
   vlog_check_stmts(v);

   vlog_check_const_func(v);
   vlog_check_automatic_refs(v);
   vlog_visit_only(v, vlog_check_func_fork_cb, v, V_FORK);

   // See 1800-2023 section 13.4
   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++)
      vlog_check_no_timing(vlog_stmt(v, i), "functions", true);
}

static void vlog_check_task_decl(vlog_node_t v)
{
   vlog_check_static_ref(v);

   const int nports = vlog_ports(v);
   for (int i = 0; i < nports; i++)
      vlog_check(vlog_port(v, i));

   vlog_check_decls(v);
   vlog_check_stmts(v);

   vlog_check_automatic_refs(v);

   if (vlog_flags(v) & VLOG_F_PACKAGE) {
      vlog_set_flags(v, VLOG_F_CONST);
      vlog_check_const_func(v);
   }
}

static void vlog_check_exports(vlog_node_t v)
{
   // A name cannot be both declared and exported from another package, see
   // 1800-2023 section 26.6

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t e = vlog_decl(v, i);
      if (vlog_kind(e) != V_EXPORT_DECL || !vlog_has_ident(e))
         continue;

      for (int j = 0; j < ndecls; j++) {
         vlog_node_t d = vlog_decl(v, j);
         const vlog_kind_t kind = vlog_kind(d);
         if (kind == V_EXPORT_DECL || kind == V_IMPORT_DECL
             || !vlog_has_ident(d) || vlog_ident(d) != vlog_ident(e))
            continue;

         diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(e));
         diag_printf(diag, "%pQ cannot be exported from another package as it "
                     "is also declared in this one", vlog_ident(e));
         diag_hint(diag, vlog_loc(d), "%pQ declared here", vlog_ident(e));
         diag_emit(diag);
         break;
      }
   }
}

static void vlog_check_package(vlog_node_t v)
{
   vlog_check_exports(v);

   // Subroutines may be called before they are declared so assume all are
   // independent of the variables in the package to begin with

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if ((vlog_kind(d) == V_FUNC_DECL || vlog_kind(d) == V_TASK_DECL)
          && !vlog_uses_objects(d))
         vlog_set_flags(d, VLOG_F_CONST);
   }

   vlog_check_decls(v);

   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (vlog_kind(d) == V_NET_DECL)
         error_at(vlog_loc(d), "net %pQ cannot be declared in a package or "
                  "outside a module", vlog_ident(d));
   }

   for (bool changed = true; changed; ) {
      changed = false;

      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(v, i);
         if (vlog_kind(d) != V_FUNC_DECL && vlog_kind(d) != V_TASK_DECL)
            continue;
         else if (!(vlog_flags(d) & VLOG_F_CONST))
            continue;

         vlog_visit_only(d, vlog_const_calls_cb, d, V_USER_FCALL);
         vlog_visit_only(d, vlog_const_calls_cb, d, V_USER_TCALL);

         changed |= !(vlog_flags(d) & VLOG_F_CONST);
      }
   }
}

static void vlog_check_primitive(vlog_node_t udp)
{
   const int nports = vlog_ports(udp);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(udp, i);

      if (vlog_has_ref(p)) {
         vlog_node_t decl = vlog_ref(p);
         if (vlog_kind(decl) != V_PORT_DECL) {
            error_at(vlog_loc(p), "%pQ is not declared as a port",
                     vlog_ident(p));
            continue;
         }

         if (i == 0 && vlog_subkind(decl) != V_PORT_OUTPUT) {
            diag_t *d = diag_new(DIAG_ERROR, vlog_loc(p));
            diag_printf(d, "the first port of a primitive must be an output");
            diag_hint(d, vlog_loc(decl), "port declaration here");
            diag_emit(d);
         }
         else if (i > 0 && vlog_subkind(decl) != V_PORT_INPUT) {
            diag_t *d = diag_new(DIAG_ERROR, vlog_loc(p));
            diag_printf(d, "all ports of a primitive except the first must "
                        "be inputs");
            diag_hint(d, vlog_loc(decl), "port declaration here");
            diag_emit(d);
         }
      }
   }

   assert(vlog_stmts(udp) == 1);

   vlog_node_t table = vlog_stmt(udp, 0);
   assert(vlog_kind(table) == V_UDP_TABLE);

   const vlog_udp_kind_t kind = vlog_subkind(table);
   const int expect = kind == V_UDP_SEQ ? nports + 1 : nports;

   const int nparams = vlog_params(table);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t row = vlog_param(table, i);
      assert(vlog_kind(row) == V_UDP_ENTRY);

      const int nsymbols = vlog_params(row);
      if (nsymbols != expect) {
         error_at(vlog_loc(row), "expected %d symbols in UDP table entry but "
                  "have %d", expect, nsymbols);
         break;
      }
   }
}

static void vlog_check_dimension(vlog_node_t v)
{
   if (vlog_is_assoc_dim(v)) {
      if (vlog_has_type(v) && !vlog_is_key_type(vlog_type(v)))
         error_at(vlog_loc(v), "sorry, associative arrays with an index of "
                  "this type are not supported");
      return;
   }
   else if (vlog_is_dynamic_dim(v) && !vlog_has_left(v))
      return;

   vlog_node_t left = vlog_left(v);
   vlog_check_expr(left);

   vlog_node_t right = vlog_right(v);
   vlog_check_expr(right);

   vlog_node_t bounds[] = { left, right };
   for (int i = 0; i < ARRAY_LEN(bounds); i++) {
      if (vlog_kind(bounds[i]) == V_NUMBER
          && !number_is_defined(vlog_number(bounds[i]))) {
         error_at(vlog_loc(bounds[i]), "the bounds of a range cannot have "
                  "unknown bits");
         break;
      }
   }
}

static void vlog_check_localparam(vlog_node_t v)
{
   if (vlog_has_value(v)) {
      vlog_node_t value = vlog_value(v);
      vlog_check_self_ref(v, value);
      if (vlog_ranges(v) > 0)
         vlog_check_array_param(v, value);
      else
         vlog_check_param_value(v, value, vlog_check_expr(value));
   }
   else
      error_at(vlog_loc(v), "local parameter declaration must have a "
               "default value");
}

static void vlog_check_defparam(vlog_node_t v)
{
   vlog_check_expr(vlog_value(v));
}

static void vlog_check_case(vlog_node_t v)
{
   const bool is_inside = vlog_subkind(v) == V_CASE_INSIDE;

   vlog_node_t value = vlog_value(v);
   const bool is_string = vlog_is_string(value);
   type_mask_t mask = TM_ERROR;

   if (is_inside)
      vlog_check_inside_operand(value, is_string, false);
   else
      mask = vlog_check_expr(value);

   bool seen_default = false;
   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      assert(vlog_kind(item) == V_CASE_ITEM);

      const int nparams = vlog_params(item);
      if (nparams == 0 && !seen_default)
         seen_default = true;
      else if (nparams == 0)
         error_at(vlog_loc(item), "multiple default statements within a single "
                  "case statement");

      if (is_inside)
         vlog_check_inside_items(item, is_string);
      else {
         for (int j = 0; j < nparams; j++) {
            vlog_node_t p = vlog_param(item, j);
            if (is_string || vlog_is_string(p))
               vlog_check_same_type(value, mask, p, vlog_check_expr(p));
         }
      }

      vlog_check_stmts(item);
   }
}

static void vlog_check_loop_expr(vlog_node_t v)
{
   const type_mask_t mask = vlog_check_expr(v);
   if (mask != TM_ERROR && only_string(mask))
      error_at(vlog_loc(v), "value of type '%s' cannot control a loop",
               type_mask_str(mask));
}

static void vlog_check_for_loop(vlog_node_t v)
{
   vlog_node_t init = vlog_left(v);
   assert(vlog_kind(init) == V_FOR_INIT);
   vlog_check_decls(init);
   vlog_check_stmts(init);

   if (vlog_has_value(v))
      vlog_check_loop_expr(vlog_value(v));

   vlog_node_t step = vlog_right(v);
   assert(vlog_kind(step) == V_FOR_STEP);
   vlog_check_stmts(step);

   vlog_check_stmts(v);
}

static void vlog_check_repeat(vlog_node_t v)
{
   vlog_check_loop_expr(vlog_value(v));

   vlog_check_stmts(v);
}

static void vlog_check_while(vlog_node_t v)
{
   vlog_check_loop_expr(vlog_value(v));

   vlog_check_stmts(v);
}

static void vlog_check_foreach(vlog_node_t v)
{
   vlog_node_t value = vlog_value(v);
   switch (vlog_kind(value)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
      break;
   case V_BIT_SELECT:
      value = vlog_value(value);
      break;
   default:
      error_at(vlog_loc(value), "a foreach loop must have the name of an "
               "array");
      return;
   }

   if (!vlog_has_ref(value))
      return;   // Was earlier error

   vlog_check_expr_or_array(vlog_value(v));

   vlog_node_t decl = vlog_ref(value);
   switch (vlog_kind(decl)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_LOCAL_DECL:
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      break;
   case V_FUNC_DECL:
      if (vlog_is_array(decl) || vlog_is_dynamic(decl))
         break;   // Result of the enclosing function
      // Fall-through
   default:
      error_at(vlog_loc(value), "%pQ is not an array", vlog_ident(value));
      return;
   }

   vlog_node_t dt = vlog_get_type(decl);
   const int nunpacked =
      vlog_kind(decl) == V_FUNC_DECL ? 0 : vlog_ranges(decl);
   int npacked = 1;    // The bits of a packed structure
   if (dt != NULL && vlog_kind(dt) == V_DATA_TYPE)
      npacked = vlog_ranges(dt) + vlog_has_type(dt);
   const int nvars = vlog_decls(v);

   if (vlog_has_dynamic_dims(decl)) {
      const int ndims = vlog_shape_unpacked(vlog_shape_of(vlog_value(v)));
      const bool is_packed = dt != NULL
         && (vlog_kind(dt) == V_DATA_TYPE
             || (vlog_kind(dt) == V_STRUCT_DECL
                 && (vlog_flags(dt) & VLOG_F_PACKED)));
      if (nvars > ndims + (is_packed ? npacked : 0))
         error_at(vlog_loc(value), "foreach loop has %d variables but %pQ "
                  "only has %d dimensions", nvars, vlog_ident(value),
                  ndims + (is_packed ? npacked : 0));

      const vlog_shape_t shape = vlog_shape_of(vlog_value(v));
      for (int i = 0; i < MIN(nvars, ndims); i++) {
         vlog_node_t dim = vlog_shape_dim(shape, i);
         if (vlog_is_assoc_dim(dim) && !vlog_has_type(dim)
             && vlog_kind(vlog_decl(v, i)) != V_EMPTY)
            error_at(vlog_loc(vlog_decl(v, i)), "a foreach loop cannot be "
                     "used with a wildcard index");
      }
   }
   else if (dt != NULL && vlog_kind(dt) == V_DATA_TYPE
            && vlog_subkind(dt) == DT_STRING) {
      if (nunpacked > 0 && nvars > nunpacked)
         error_at(vlog_loc(value), "sorry, foreach loops over the characters "
                  "of an array of strings are not supported");
      else if (nvars > MAX(1, nunpacked))
         error_at(vlog_loc(value), "foreach loop over a string must have one "
                  "variable");
   }
   else if (vlog_kind(vlog_value(v)) == V_BIT_SELECT)
      error_at(vlog_loc(value), "sorry, a foreach loop over part of an array "
               "of fixed size is not supported");
   else if (nvars > nunpacked + npacked)
      error_at(vlog_loc(value), "foreach loop has %d variables but %pQ only "
               "has %d dimensions", nvars, vlog_ident(value),
               nunpacked + npacked);

   vlog_check_stmts(v);
}

bool vlog_order_named_args(vlog_node_t v, vlog_node_t sub)
{
   // Replace arguments associated by name with the equivalent positional
   // arguments, see 1800-2023 section 13.5.4

   const int nparams = vlog_params(v);
   const int nports = vlog_ports(sub);

   int named = 0;
   while (named < nparams && vlog_kind(vlog_param(v, named)) != V_PORT_CONN)
      named++;

   if (named == nparams)
      return true;

   vlog_node_t *args LOCAL =
      xcalloc_array(MAX(nparams, nports), sizeof(vlog_node_t));

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (i < named) {
         args[i] = p;
         continue;
      }
      else if (vlog_kind(p) != V_PORT_CONN) {
         error_at(vlog_loc(p), "positional argument cannot follow an argument "
                  "associated by name");
         return false;
      }

      int pos = 0;
      for (; pos < nports; pos++) {
         vlog_node_t port = vlog_port(sub, pos);
         if (vlog_has_ident(port) && vlog_ident(port) == vlog_ident(p))
            break;
      }

      if (pos == nports) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(p));
         diag_printf(d, "%pQ does not have an argument named %pQ",
                     vlog_ident(sub), vlog_ident(p));
         diag_hint(d, vlog_loc(sub), "%pQ declared here", vlog_ident(sub));
         diag_emit(d);
         return false;
      }
      else if (args[pos] != NULL) {
         error_at(vlog_loc(p), "argument %pQ already has a value",
                  vlog_ident(p));
         return false;
      }

      if (vlog_has_value(p))
         args[pos] = vlog_value(p);
      else {
         args[pos] = vlog_new(V_EMPTY);
         vlog_set_loc(args[pos], vlog_loc(p));
      }
   }

   for (int i = 0; i < MAX(nparams, nports); i++) {
      if (args[i] == NULL) {
         args[i] = vlog_new(V_EMPTY);
         vlog_set_loc(args[i], vlog_loc(v));
      }

      if (i < nparams)
         vlog_set_param(v, i, args[i]);
      else
         vlog_add_param(v, args[i]);
   }

   return true;
}

static void vlog_check_argument(vlog_node_t port, vlog_node_t arg,
                                type_mask_t mask)
{
   // Other types are converted

   vlog_check_enum_value(port, arg);

   type_mask_t pmask = get_type_mask(port);
   if (vlog_is_array(port) || vlog_is_array(arg)
       || vlog_is_dynamic(port) || vlog_is_dynamic(arg)
       || (pmask & (TM_STRUCT | TM_QUEUE | TM_CLASS))
       || (mask != TM_ERROR && (mask & (TM_STRUCT | TM_QUEUE | TM_CLASS)))
       || only_string(pmask) || only_string(mask)) {
      // The value of an output is assigned to the argument
      if ((pmask & mask & TM_CLASS) && vlog_kind(port) == V_TF_PORT_DECL
          && vlog_subkind(port) == V_PORT_OUTPUT)
         vlog_check_same_type(arg, mask, port, pmask);
      else
         vlog_check_same_type(port, pmask, arg, mask);
   }
}

static bool vlog_can_pass_by_ref(vlog_node_t v)
{
   // See 1800-2023 section 13.5.2

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v))
         return true;   // Was an earlier error

      switch (vlog_kind(vlog_ref(v))) {
      case V_VAR_DECL:
      case V_LOCAL_DECL:
      case V_TF_PORT_DECL:
      case V_FUNC_DECL:
         return true;
      case V_PORT_DECL:
         return !vlog_is_net(v);
      default:
         return false;
      }
   case V_HIER_REF:
      return !vlog_has_ref(v) || vlog_kind(vlog_ref(v)) == V_VAR_DECL;
   case V_BIT_SELECT:
      {
         // Only elements of unpacked arrays
         vlog_node_t value = vlog_value(v);
         const vlog_shape_t s = vlog_shape_of(value);
         const int ndims = s.decl != NULL && vlog_has_dynamic_dims(s.decl)
            ? vlog_shape_unpacked(s) : vlog_unpacked_dims(value);
         return vlog_params(v) <= ndims && vlog_can_pass_by_ref(value);
      }
   case V_MEMBER_REF:
      {
         vlog_node_t value = vlog_value(v), type = vlog_get_type(value);
         return (type == NULL || vlog_kind(type) == V_CLASS_DECL
                 || (vlog_kind(type) == V_STRUCT_DECL
                     && !(vlog_flags(type) & VLOG_F_PACKED)))
            && vlog_can_pass_by_ref(value);
      }
   default:
      return false;
   }
}

static void vlog_check_not_this(vlog_node_t v)
{
   if (vlog_kind(v) == V_REF && vlog_has_ref(v)
       && vlog_ident(v) == ident_new("this")
       && vlog_kind(vlog_ref(v)) == V_TF_PORT_DECL)
      error_at(vlog_loc(v), "the handle \'this\' cannot be modified");
}

static void vlog_check_ref_argument(vlog_node_t port, vlog_node_t arg)
{
   if (!vlog_can_pass_by_ref(arg)) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(arg));
      diag_printf(d, "the argument for %pQ must be a variable, an element of "
                  "an unpacked array, or a member of an unpacked structure as "
                  "it is passed by reference", vlog_ident(port));
      diag_hint(d, vlog_loc(port), "%pQ declared here", vlog_ident(port));
      diag_emit(d);
   }
   else if (vlog_subkind(port) == V_PORT_REF) {
      vlog_check_variable_lvalue(arg, arg);
      vlog_check_not_this(arg);
   }
}

static bool vlog_check_call_args(vlog_node_t v, vlog_node_t sub)
{
   if (!vlog_order_named_args(v, sub))
      return false;

   const int nparams = vlog_params(v);
   const int nports = vlog_ports(sub);

   LOCAL_BIT_MASK optmask;
   mask_init(&optmask, nports);

   for (int i = 0; i < nports; i++) {
      if (vlog_has_value(vlog_port(sub, i)))
         mask_set(&optmask, i);
   }

   const int minargs = nports - mask_popcount(&optmask);

   if (nparams > nports || nparams < minargs) {
      // The object is not one of the arguments of a method
      const int this = !!(vlog_flags(sub) & VLOG_F_METHOD);

      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "expected ");
      if (minargs < nports && nparams < nports)
         diag_printf(d, "at least %d ", minargs - this);
      else if (minargs < nports && nparams > nports)
         diag_printf(d, "at most %d ", nports - this);
      else
         diag_printf(d, "%d ", nports - this);
      diag_printf(d, "argument%s for %pQ but have %d",
                  minargs - this != 1 ? "s" : "", vlog_ident(sub),
                  nparams - this);
      diag_hint(d, vlog_loc(sub), "%pQ declared here", vlog_ident(sub));
      diag_emit(d);
      return true;
   }

   for (int i = 0; i < nports; i++) {
      vlog_node_t port = vlog_port(sub, i);
      if (!vlog_has_ident(port) && error_count() > 0)
         return true;   // Was an earlier error

      if (i < nparams) {
         vlog_node_t p = vlog_param(v, i);
         type_mask_t pmask = vlog_check_expr_or_array(p);

         if (vlog_kind(p) != V_EMPTY)
            vlog_check_argument(port, p, pmask);

         if (vlog_kind(p) == V_EMPTY && !vlog_has_value(port)) {
            diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
            diag_printf(d, "%pQ argument %pQ cannot be empty as it does "
                        "not have a default value", vlog_ident(sub),
                        vlog_ident(port));
            diag_hint(d, vlog_loc(port), "%pQ declared here",
                      vlog_ident(port));
            diag_emit(d);
         }
         else if (vlog_kind(p) != V_EMPTY && vlog_is_ref_port(port))
            vlog_check_ref_argument(port, p);
         else if (vlog_kind(p) != V_EMPTY
                  && vlog_subkind(port) != V_PORT_INPUT)
            vlog_check_variable_lvalue(p, p);
      }
      else if (!mask_test(&optmask, i)) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
         diag_printf(d, "missing %pQ argument %pQ without a default value",
                     vlog_ident(sub), vlog_ident(port));
         diag_hint(d, vlog_loc(port), "%pQ declared here", vlog_ident(port));
         diag_emit(d);
      }
   }

   return true;
}

static void vlog_check_hier_args(vlog_node_t v)
{
   // The order of the arguments is not known until elaboration

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) != V_PORT_CONN)
         vlog_check_expr_or_array(p);
      else if (vlog_has_value(p))
         vlog_check_expr_or_array(vlog_value(p));
   }
}

static void vlog_check_user_tcall(vlog_node_t v)
{
   if (vlog_has_value(v) && vlog_is_virtual_ref(vlog_value(v))) {
      if (vlog_check_expr(vlog_value(vlog_value(v))) == TM_ERROR)
         return;
   }
   else if (vlog_has_value(v)) {
      // Hierarchical task name is resolved during elaboration
      vlog_check_expr(vlog_value(v));
      vlog_check_hier_args(v);
      return;
   }

   vlog_node_t func = vlog_ref(v);
   if (vlog_kind(func) == V_FUNC_DECL) {
      // See 1800-2023 section 13.4.1
      if (vlog_has_type(func))
         warn_at(vlog_loc(v), "ignoring result of function %pQ called as a "
                 "statement", vlog_ident(func));
   }
   else if (vlog_kind(func) != V_TASK_DECL) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "%pQ is not a task", vlog_ident(func));
      diag_hint(d, vlog_loc(func), "%pQ declared here", vlog_ident(func));
      diag_emit(d);
      return;
   }

   vlog_check_call_args(v, func);
}

static void vlog_check_super_call(vlog_node_t v)
{
   // TODO: vlog_check_call_args()
}

static void vlog_check_deassign(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);

   vlog_check_expr(target);
   vlog_check_variable_lvalue(target, target);
}

static void vlog_check_return(vlog_node_t v)
{
   if (!vlog_has_ref(v))
      return;   // Was earlier error

   vlog_node_t subr = vlog_ref(v);
   const vlog_kind_t kind = vlog_kind(subr);

   if (kind == V_FUNC_DECL && !vlog_has_type(subr)) {
      if (vlog_has_value(v))
         error_at(vlog_loc(v), "return statement in a void function cannot "
                  "have an expression");
   }
   else if (kind == V_FUNC_DECL && !vlog_has_value(v))
      error_at(vlog_loc(v), "return statement in a non-void function must "
               "have an expression");
   else if (kind == V_TASK_DECL && vlog_has_value(v))
      error_at(vlog_loc(v), "return statement in a task cannot have an "
               "expression");
   else if (kind == V_FUNC_DECL) {
      vlog_node_t value = vlog_value(v);
      vlog_check_argument(subr, value, vlog_check_expr_or_array(value));
   }
}

static void implicit_event_cb(vlog_node_t v, void *context)
{
   bool *found = context;

   if (*found || !vlog_is_heap_object(v)
       || vlog_kind(vlog_ref(v)) != V_VAR_DECL || vlog_watch_array(v))
      return;

   const bool is_virtual = vlog_is_virtual_type(vlog_get_type(v));
   warn_at(vlog_loc(v), "the procedure is not resumed by a change of %pQ as "
           "it is a %s", vlog_ident(v),
           is_virtual ? "virtual interface"
           : "dynamic array or an object of a class");
   *found = true;
}

static void implicit_call_cb(vlog_node_t v, void *context)
{
   // The procedure also waits for the variables read by a function

   hset_t *seen = context;

   if (!vlog_has_ref(v) || hset_contains(seen, vlog_ref(v)))
      return;

   vlog_node_t func = vlog_ref(v);
   hset_insert(seen, func);

   bool found = false;
   const int nstmts = vlog_stmts(func);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(func, i);
      vlog_visit_only(s, implicit_event_cb, &found, V_REF);
      vlog_visit_only(s, implicit_call_cb, seen, V_USER_FCALL);
   }
}

static void vlog_check_timing(vlog_node_t v)
{
   vlog_node_t ctrl = vlog_value(v);
   vlog_check(ctrl);
   vlog_check_stmts(v);

   if (vlog_kind(ctrl) == V_EVENT_CONTROL && vlog_params(ctrl) == 0) {
      bool found = false;
      vlog_visit_only(v, implicit_event_cb, &found, V_REF);
   }
}

static void vlog_check_if(vlog_node_t v)
{
   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++)
      vlog_check(vlog_cond(v, i));
}

static void vlog_check_if_generate(vlog_node_t v)
{
   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);
      assert(vlog_kind(c) == V_COND);

      if (vlog_has_value(c)) {
         vlog_node_t value = vlog_value(c);
         vlog_check_expr(value);
      }

      vlog_check_stmts(c);
   }
}

static type_mask_t vlog_check_condition(vlog_node_t v)
{
   type_mask_t mask = vlog_check_expr(v);
   if (mask != TM_ERROR
       && ((mask & (TM_STRUCT | TM_UNION)) || only_string(mask))) {
      error_at(vlog_loc(v), "value of type '%s' cannot be used as a "
               "condition", type_mask_str(mask));
      return TM_ERROR;
   }

   return mask;
}

static void vlog_check_cond(vlog_node_t v)
{
   if (vlog_has_value(v))
      vlog_check_condition(vlog_value(v));

   vlog_check_stmts(v);
}

static void queue_event_cb(vlog_node_t v, void *context)
{
   if (vlog_is_queue_method(v))
      error_at(vlog_loc(v), "sorry, waiting for a change of a semaphore or "
               "mailbox is not supported: use one of the methods which "
               "block");
}

static void vlog_check_event_control(vlog_node_t v)
{
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      vlog_check_expr(p);

      // The condition after "iff" is only read when the event happens
      if (vlog_kind(p) == V_EVENT) {
         vlog_node_t value = vlog_value(p);
         if (vlog_is_dynamic(value) || vlog_is_array(value))
            vlog_check_no_heap_objects(value, "waiting");
         else
            vlog_visit_only(value, watch_array_cb, NULL, V_REF);
      }
   }

   vlog_visit_only(v, queue_event_cb, NULL, V_METHOD_CALL);
}

static void vlog_check_delay_control(vlog_node_t v)
{
   vlog_check_expr(vlog_value(v));
   vlog_check_params(v);
}

static bool vlog_same_virtual_type(vlog_node_t a, vlog_node_t b, bool derived)
{
   vlog_node_t atype = vlog_value_type(a), btype = vlog_value_type(b);
   if (atype == NULL || btype == NULL || is_dependent_type(atype)
       || is_dependent_type(btype))
      return true;
   else if (derived && vlog_kind(atype) == V_CLASS_DECL
            && vlog_kind(btype) == V_CLASS_DECL)
      return vlog_is_derived(atype, btype);
   else
      return vlog_type_match(a, b);
}

static void vlog_check_class_decl(vlog_node_t v)
{
   if (vlog_flags(v) & VLOG_F_TEMPLATE)
      return;   // Not parsed yet

   // Methods and static members are declared in the enclosing scope

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (vlog_kind(d) != V_REF)
         vlog_check(d);
   }

   vlog_node_t base = vlog_base_class(v);
   if (base == NULL)
      return;

   for (int i = 0; i < ndecls; i++) {
      vlog_node_t ref = vlog_decl(v, i), owner;
      if (vlog_kind(ref) != V_REF)
         continue;

      vlog_node_t d = vlog_ref(ref);
      const vlog_kind_t kind = vlog_kind(d);
      if ((kind != V_FUNC_DECL && kind != V_TASK_DECL)
          || !(vlog_flags(d) & VLOG_F_VIRTUAL))
         continue;

      vlog_node_t prev = vlog_class_member(base, vlog_ident(ref), &owner);
      if (prev == NULL || vlog_kind(prev) != kind
          || !(vlog_flags(prev) & VLOG_F_VIRTUAL))
         continue;

      // See 1800-2023 section 8.20
      vlog_node_t wrong = NULL;
      if (kind == V_FUNC_DECL && vlog_has_type(d)
          && !vlog_same_virtual_type(d, prev, true))
         wrong = d;

      const int nports = vlog_ports(d);
      for (int j = 1; wrong == NULL && j < nports; j++) {
         vlog_node_t p = vlog_port(d, j), q = vlog_port(prev, j);
         if (vlog_subkind(p) != vlog_subkind(q)
             || !vlog_same_virtual_type(p, q, false))
            wrong = p;
      }

      if (wrong == NULL)
         continue;

      diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(wrong));
      if (wrong == d)
         diag_printf(diag, "the result of %pQ does not have the same type",
                     vlog_ident(ref));
      else
         diag_printf(diag, "argument %pQ of %pQ is not the same",
                     vlog_ident(wrong), vlog_ident(ref));
      diag_printf(diag, " as in the virtual method of class %pQ",
                  vlog_ident(owner));
      diag_hint(diag, vlog_loc(prev), "virtual method declared here");
      diag_emit(diag);
   }
}

static void vlog_check_module(vlog_node_t v)
{
   const int nports = vlog_ports(v);
   for (int i = 0; i < nports; i++) {
      vlog_node_t ref = vlog_port(v, i);
      if (!vlog_has_ref(ref))
         error_at(vlog_loc(ref), "missing port declaration for %pQ",
                  vlog_ident(ref));
   }

   vlog_check_decls(v);
   vlog_check_stmts(v);

   if (vlog_is_interface(v)) {
      const int ndecls = vlog_decls(v);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(v, i);
         if (vlog_kind(d) == V_VAR_DECL && vlog_has_type(d)
             && vlog_is_virtual_type(vlog_get_type(d))
             && strpbrk(istr(vlog_ident(d)), "#:") == NULL)
            error_at(vlog_loc(d), "virtual interface %pQ cannot be declared "
                     "in an interface", vlog_ident(d));
      }
   }
}

static void vlog_check_inout_terminal(vlog_node_t v)
{
   // See 1800-2023 section 28.8

   while (vlog_kind(v) == V_BIT_SELECT || vlog_kind(v) == V_PART_SELECT)
      v = vlog_value(v);

   if (vlog_kind(v) == V_REF && vlog_has_ref(v)
       && vlog_kind(vlog_ref(v)) == V_VAR_DECL)
      error_at(vlog_loc(v), "variable %pQ cannot be connected to a "
               "bidirectional terminal", vlog_ident(v));
}

static void vlog_check_gate_inst(vlog_node_t v)
{
   vlog_check_ranges(v);

   if (vlog_has_delay(v))
      vlog_check(vlog_delay(v));

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      vlog_check_expr(p);
      vlog_check_no_stream(p);
   }

   switch (vlog_subkind(v)) {
   case V_GATE_TRAN:
   case V_GATE_TRANIF0:
   case V_GATE_TRANIF1:
   case V_GATE_RTRAN:
   case V_GATE_RTRANIF0:
   case V_GATE_RTRANIF1:
      vlog_check_inout_terminal(vlog_target(v));
      vlog_check_inout_terminal(vlog_param(v, 0));
      break;
   default:
      break;
   }
}

static void vlog_check_inst_list(vlog_node_t v)
{
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      vlog_check(vlog_param(v, i));

   vlog_check_stmts(v);
}

typedef void (*vlog_found_fn_t)(vlog_node_t, void *);

static void vlog_find_timing(vlog_node_t v, bool func, vlog_found_fn_t fn,
                             void *context)
{
   switch (vlog_kind(v)) {
   case V_FORK:
      if (func)
         break;   // Checked by vlog_check_func_fork_cb
      // Fall-through
   case V_TIMING:
   case V_WAIT:
      (*fn)(v, context);
      break;
   case V_VOID_CALL:
      if (vlog_is_blocking_method(vlog_value(v))
          && vlog_subkind(vlog_value(v)) != V_METHOD_PROCESS_KILL)
         (*fn)(v, context);
      break;
   case V_BASSIGN:
      if (vlog_has_delay(v))
         (*fn)(v, context);
      break;
   case V_IF:
      {
         const int nconds = vlog_conds(v);
         for (int i = 0; i < nconds; i++)
            vlog_find_timing(vlog_cond(v, i), func, fn, context);
      }
      break;
   case V_COND:
   case V_SEQ_BLOCK:
   case V_CASE:
   case V_CASE_ITEM:
   case V_FOR_LOOP:
   case V_WHILE:
   case V_DO_WHILE:
   case V_REPEAT:
   case V_FOREVER:
   case V_FOREACH:
      {
         const int nstmts = vlog_stmts(v);
         for (int i = 0; i < nstmts; i++)
            vlog_find_timing(vlog_stmt(v, i), func, fn, context);
      }
      break;
   default:
      break;
   }
}

static void vlog_report_timing_cb(vlog_node_t v, void *context)
{
   error_at(vlog_loc(v), "%s cannot contain timing controls",
            (const char *)context);
}

static void vlog_first_timing_cb(vlog_node_t v, void *context)
{
   vlog_node_t *first = context;
   if (*first == NULL)
      *first = v;
}

static void vlog_check_no_timing(vlog_node_t v, const char *where, bool func)
{
   vlog_find_timing(v, func, vlog_report_timing_cb, (void *)where);
}

static void vlog_final_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 9.2.3

   if (vlog_kind(v) == V_NBASSIGN)
      error_at(vlog_loc(v), "a non-blocking assignment in a final procedure "
               "never has an effect");
   else if (vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_TASK_DECL)
      rule_at(vlog_loc(v), "task %pQ should not be called in a final "
              "procedure", vlog_ident(vlog_ref(v)));
}

static void vlog_check_always_ff(vlog_node_t v)
{
   // See 1800-2023 section 9.2.2.4.  The simulation is the same as that of
   // an always procedure so only one which never waits is an error.

   if (vlog_stmts(v) == 0)
      return;

   vlog_node_t s = vlog_stmt(v, 0), found = NULL;
   if (vlog_kind(s) == V_TIMING && vlog_kind(vlog_value(s)) == V_EVENT_CONTROL) {
      const int nstmts = vlog_stmts(s);
      for (int i = 0; i < nstmts; i++)
         vlog_find_timing(vlog_stmt(s, i), false, vlog_first_timing_cb, &found);

      if (found != NULL)
         rule_at(vlog_loc(found), "an always_ff procedure should not contain "
                 "timing controls after the event control");
   }
   else {
      vlog_find_timing(s, false, vlog_first_timing_cb, &found);

      if (found != NULL)
         rule_at(vlog_loc(found), "an always_ff procedure should start with "
                 "an event control");
      else
         error_at(vlog_loc(v), "an always_ff procedure must have an event "
                  "control");
   }
}

static void vlog_check_assert(vlog_node_t v)
{
   const vlog_assert_kind_t kind = vlog_subkind(v);
   if (kind == V_ASSERT_CONCURRENT)
      return;   // Not checked yet
   else if (kind >= V_ASSERT_UNIQUE)
      return;   // Added by the parser

   vlog_check_expr(vlog_value(v));

   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);
      vlog_check_stmts(c);

      if (kind == V_ASSERT_IMMEDIATE || vlog_stmts(c) == 0)
         continue;

      // See 1800-2023 section 16.4
      vlog_node_t s = vlog_stmt(c, 0);
      switch (vlog_kind(s)) {
      case V_SYS_TCALL:
      case V_USER_TCALL:
      case V_VOID_CALL:
      case V_USER_FCALL:
         break;
      default:
         error_at(vlog_loc(s), "the action of a deferred assertion must be a "
                  "call of a subroutine");
      }
   }
}

static void vlog_check_property(vlog_node_t v)
{
   if (vlog_subkind(v) == V_PROP_BOOL) {
      vlog_check_expr(vlog_value(v));
      return;
   }

   if (vlog_has_left(v))
      vlog_check_expr(vlog_left(v));

   if (vlog_has_value(v) && vlog_kind(vlog_value(v)) != V_EMPTY)
      vlog_check_expr(vlog_value(v));

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      vlog_check_property(vlog_param(v, i));
}

static void vlog_check_concurrent(vlog_node_t v)
{
   if (vlog_subkind(v) == V_CHECK_DISABLE) {
      vlog_check_expr(vlog_value(v));
      return;
   }

   vlog_check_property(vlog_value(v));

   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++)
      vlog_check_stmts(vlog_cond(v, i));
}

static void vlog_check_sample(vlog_node_t v)
{
   vlog_check_expr(vlog_value(v));

   if (vlog_kind(vlog_param(v, 0)) != V_EMPTY)
      vlog_check_expr(vlog_param(v, 0));

   if (vlog_kind(vlog_param(v, 1)) != V_EMPTY)
      vlog_check_expr(vlog_param(v, 1));
}

static void vlog_check_always(vlog_node_t v)
{
   vlog_check_stmts(v);

   switch (vlog_subkind(v)) {
   case V_ALWAYS_COMB:
   case V_ALWAYS_LATCH:
      // See 1800-2023 section 9.2.2.2
      if (vlog_stmts(v) > 0) {
         vlog_check_no_timing(vlog_stmt(v, 0), "always_comb and always_latch "
                              "procedures", false);

         bool found = false;
         vlog_visit_only(v, implicit_event_cb, &found, V_REF);

         hset_t *seen = hset_new(16);
         vlog_visit_only(v, implicit_call_cb, seen, V_USER_FCALL);
         hset_free(seen);
      }
      break;
   case V_ALWAYS_FF:
      vlog_check_always_ff(v);
      break;
   default:
      break;
   }
}

static void vlog_check_mod_inst(vlog_node_t v)
{
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      vlog_check(vlog_param(v, i));
}

static void vlog_check_conn_value(vlog_node_t v)
{
   if (!vlog_check_named_event(v))
      vlog_check_expr_or_array(v);

   vlog_check_no_inc_dec(v);
   vlog_check_no_heap_objects(v, "a port connection which waits");
}

static void vlog_check_modport_target(vlog_node_t v)
{
   vlog_node_t prefix = v;
   for (;;) {
      switch (vlog_kind(prefix)) {
      case V_BIT_SELECT:
      case V_PART_SELECT:
      case V_MEMBER_REF:
         prefix = vlog_value(prefix);
         continue;
      case V_REF:
         switch (vlog_kind(vlog_ref(prefix))) {
         case V_NET_DECL:
         case V_VAR_DECL:
         case V_PORT_DECL:
            return;
         default:
            break;
         }
         break;
      case V_CONCAT:
         return;
      default:
         break;
      }

      error_at(vlog_loc(v), "an output of a modport must be a net or "
               "variable");
      return;
   }
}

static void vlog_check_untyped_pattern(vlog_node_t v);

static void vlog_check_port_conn(vlog_node_t v)
{
   if (!vlog_has_value(v))
      return;

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) == V_MOD_REF)
      vlog_check_mod_ref(value);   // Connected to an interface port
   else if (vlog_kind(value) == V_PATTERN_EXPR && !vlog_has_type(value))
      vlog_check_untyped_pattern(value);
   else
      vlog_check_conn_value(value);
}

static void vlog_check_modport(vlog_node_t v)
{
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) == V_REF) {
         // Imported task or function
         if (!vlog_has_ref(p))
            continue;   // Was earlier error

         const vlog_kind_t kind = vlog_kind(vlog_ref(p));
         if (kind != V_FUNC_DECL && kind != V_TASK_DECL)
            error_at(vlog_loc(p), "%pQ is not a task or function",
                     vlog_ident(p));
      }
      else if (vlog_has_value(p)) {
         vlog_node_t value = vlog_value(p);
         if (vlog_kind(value) == V_REF && !vlog_has_ref(value))
            continue;   // Was earlier error

         vlog_check_conn_value(value);

         if (vlog_subkind(p) != V_PORT_INPUT)
            vlog_check_modport_target(value);
      }
   }
}

static void vlog_check_untyped_pattern(vlog_node_t v)
{
   // The type is that of the parameter in the module which is only known
   // during elaboration

   if (vlog_has_value(v))
      vlog_check_expr(vlog_value(v));

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      if (vlog_has_left(item)) {
         vlog_node_t key = vlog_left(item);
         const bool is_member = vlog_kind(key) == V_REF && !vlog_has_ref(key);
         if (!is_member && !is_data_type(key))
            vlog_check_expr(key);
      }

      vlog_node_t right = vlog_right(item);
      if (vlog_kind(right) == V_PATTERN_EXPR && !vlog_has_type(right))
         vlog_check_untyped_pattern(right);
      else
         vlog_check_expr_or_array(right);
   }
}

static void vlog_check_param_assign(vlog_node_t v)
{
   if (!vlog_has_value(v))
      return;

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) == V_PATTERN_EXPR && !vlog_has_type(value))
      vlog_check_untyped_pattern(value);
   else if (!is_data_type(value))
      vlog_check_expr_or_array(value);
   else if (vlog_kind(value) == V_DATA_TYPE)
      vlog_check(value);
}

static void vlog_check_enum_name(vlog_node_t v)
{
   if (vlog_has_value(v))
      vlog_check_expr(vlog_value(v));
}

static void vlog_check_wait(vlog_node_t v)
{
   if (vlog_has_value(v))
      vlog_check_condition(vlog_value(v));

   vlog_check_stmts(v);
}

static void ref_port_in_fork_cb(vlog_node_t v, void *context)
{
   if (vlog_has_ref(v) && vlog_is_ref_port(vlog_ref(v)))
      error_at(vlog_loc(v), "argument %pQ is passed by reference and cannot "
               "be used in a process that may still run after the subroutine "
               "returns", vlog_ident(v));
}

static void vlog_check_fork(vlog_node_t v)
{
   vlog_check_decls(v);
   vlog_check_stmts(v);

   if (vlog_subkind(v) != V_JOIN_ALL) {
      // See 1800-2023 section 9.3.2
      const int nstmts = vlog_stmts(v);
      for (int i = 0; i < nstmts; i++)
         vlog_visit_only(vlog_stmt(v, i), ref_port_in_fork_cb, NULL, V_REF);
   }
}

static void vlog_check_event_trigger(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);
   if (!vlog_check_named_event(target)) {
      if (vlog_kind(target) != V_HIER_REF)
         error_at(vlog_loc(target), "the target of an event trigger must be "
                  "a named event");
      else if (vlog_has_ref(target))
         error_at(vlog_loc(target), "%pQ is not a named event",
                  vlog_ident(target));
   }
   else if (vlog_is_event_member(target)) {
      if (vlog_kind(target) == V_BIT_SELECT)
         target = vlog_value(target);
      vlog_check_expr(vlog_value(target));

      if (vlog_subkind(v) == V_TRIGGER_NONBLOCKING)
         error_at(vlog_loc(v), "sorry, a named event in an object of a class "
                  "cannot be triggered with ->>");
   }

   if (vlog_has_delay(v))
      vlog_check(vlog_delay(v));
}

static void vlog_find_fork_cb(vlog_node_t v, void *context)
{
   vlog_node_t *result = context;
   if (*result == NULL)
      *result = v;
}

static void vlog_check_no_fork(vlog_node_t v, const char *where)
{
   vlog_node_t fork = NULL;
   vlog_visit_only(v, vlog_find_fork_cb, &fork, V_FORK);

   if (fork != NULL)
      error_at(vlog_loc(fork), "%s cannot contain a fork", where);
}

static void vlog_check_func_fork_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 13.4.4

   if (vlog_subkind(v) != V_JOIN_NONE)
      error_at(vlog_loc(v), "a fork in a function must end with join_none");

   vlog_clear_flags(context, VLOG_F_CONST);
}

static type_mask_t vlog_check_mod_ref(vlog_node_t v)
{
   if (vlog_has_value(v))
      vlog_check_mod_ref(vlog_value(v));

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      vlog_check_expr(vlog_param(v, i));

   if (vlog_has_ref(v)) {
      vlog_node_t inst = vlog_ref(v);
      if (vlog_kind(inst) != V_MOD_INST
          && vlog_kind(inst) != V_INTERFACE_PORT) {
         error_at(vlog_loc(v), "prefix of hierarchical identifier is not an "
                  "instance");
         return TM_ERROR;
      }
   }

   return TM_INTEGRAL;
}

static type_mask_t vlog_check_hier_ref(vlog_node_t v)
{
   if (vlog_is_virtual_ref(v)) {
      const type_mask_t pmask = vlog_check_expr(vlog_value(v));
      return pmask == TM_ERROR ? pmask : vlog_check_ref(v);
   }

   const type_mask_t mask = vlog_check_mod_ref(vlog_value(v));

   if (vlog_has_ref(v))   // Declaration in an interface
      return vlog_check_ref(v);

   // The type is not known before the design is elaborated
   return mask == TM_ERROR ? mask : mask | TM_STRING;
}

static type_mask_t vlog_check_member_ref(vlog_node_t v)
{
   vlog_check_expr(vlog_value(v));

   if (!vlog_has_ref(v))
      return TM_ERROR;   // Member of a type parameter
   else if (vlog_is_event_member(v)) {
      error_at(vlog_loc(v), "named event %pQ cannot be used in this context",
               vlog_ident(v));
      return TM_ERROR;
   }

   return get_type_mask(vlog_ref(v));
}

static bool vlog_is_named_event(vlog_node_t v)
{
   // True if the expression is a named event or an element of an array of
   // named events

   if (vlog_is_event_member(v))
      return true;

   while (vlog_kind(v) == V_BIT_SELECT)
      v = vlog_value(v);

   switch (vlog_kind(v)) {
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
      return vlog_has_ref(v) && get_type_mask(vlog_ref(v)) == TM(DT_EVENT);
   default:
      return false;
   }
}

static bool vlog_check_named_event(vlog_node_t v)
{
   // Named events are only allowed in a few places outside of which
   // vlog_check_ref reports an error

   if (!vlog_is_named_event(v))
      return false;

   vlog_node_t prefix = v;
   int nselects = 0;
   if (vlog_kind(v) == V_BIT_SELECT) {
      vlog_check_params(v);
      nselects = vlog_params(v);
      prefix = vlog_value(v);
   }

   vlog_node_t decl = vlog_ref(prefix);
   const int ndims = vlog_kind(decl) == V_VAR_DECL ? vlog_ranges(decl) : 0;
   if (nselects > ndims)
      error_at(vlog_loc(v), "named event %pQ cannot be indexed",
               vlog_ident(prefix));
   else if (nselects < ndims)
      error_at(vlog_loc(v), "an array of named events cannot be used as a "
               "whole here");

   return true;
}

static type_mask_t vlog_check_ref(vlog_node_t v)
{
   if (!vlog_has_ref(v))
      return TM_ERROR;   // Was an earlier error

   vlog_node_t decl = vlog_ref(v);
   if (vlog_kind(decl) == V_FUNC_DECL && !vlog_has_type(decl)) {
      error_at(vlog_loc(v), "void function %pQ does not have a result",
               vlog_ident(decl));
      return TM_ERROR;
   }
   else if (vlog_kind(decl) == V_TYPE_DECL) {
      error_at(vlog_loc(v), "data type %pQ cannot be used in an expression",
               vlog_ident(decl));
      return TM_ERROR;
   }
   else if (vlog_kind(decl) == V_TASK_DECL) {
      error_at(vlog_loc(v), "task %pQ does not have a value",
               vlog_ident(decl));
      return TM_ERROR;
   }
   else if (vlog_kind(decl) == V_SEQ_BLOCK || vlog_kind(decl) == V_FORK
            || vlog_kind(decl) == V_GEN_BLOCK) {
      error_at(vlog_loc(v), "block %pQ cannot be used in an expression",
               vlog_ident(decl));
      return TM_ERROR;
   }
   else if (vlog_kind(decl) == V_MOD_INST || vlog_kind(decl) == V_GATE_INST
            || vlog_kind(decl) == V_INTERFACE_PORT) {
      error_at(vlog_loc(v), "instance %pQ cannot be used in an expression",
               vlog_ident(decl));
      return TM_ERROR;
   }

   const type_mask_t mask = get_type_mask(decl);
   if (mask == TM(DT_EVENT)) {
      error_at(vlog_loc(v), "named event %pQ cannot be used in this context",
               vlog_ident(v));
      return TM_ERROR;
   }

   return mask;
}

static bool vlog_check_scalar_index(vlog_node_t v)
{
   vlog_node_t value = vlog_value(v);
   const vlog_kind_t kind = vlog_kind(value);
   if ((kind != V_REF && kind != V_MEMBER_REF) || !vlog_has_ref(value))
      return true;

   vlog_node_t decl = vlog_ref(value);
   switch (vlog_kind(decl)) {
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
      break;
   default:
      return true;
   }

   if (vlog_ranges(decl) > 0 || vlog_has_dynamic_dims(decl))
      return true;

   vlog_node_t dt = vlog_get_type(vlog_type(decl));
   if (vlog_kind(dt) != V_DATA_TYPE || vlog_ranges(dt) > 0
       || vlog_has_type(dt) || is_dependent_type(dt))
      return true;

   switch (vlog_subkind(dt)) {
   case DT_LOGIC:
   case DT_BIT:
   case DT_IMPLICIT:
      {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
         diag_printf(d, "%pQ cannot be indexed as it has a single bit",
                     vlog_ident(value));
         diag_hint(d, vlog_loc(decl), "%pQ declared here", vlog_ident(value));
         diag_emit(d);
         return false;
      }
   default:
      return true;
   }
}

static type_mask_t vlog_check_index(vlog_node_t v)
{
   if (!vlog_check_scalar_index(v))
      return TM_ERROR;

   type_mask_t tmask = vlog_check_expr_or_array(vlog_value(v));
   if (tmask == TM_ERROR)
      return TM_ERROR;
   else if (vlog_is_dynamic(vlog_value(v)))
      return tmask;
   else if (!(tmask & TM_INTEGRAL)
            && !((tmask & (TM_STRUCT | TM_STRING | TM_QUEUE | TM_REAL
                           | TM_CLASS))
                 && vlog_is_array(vlog_value(v)))) {
      error_at(vlog_loc(v), "value of type '%s' cannot be indexed",
               type_mask_str(tmask));
      return TM_ERROR;
   }

   return tmask;
}

static void vlog_check_key(vlog_node_t dim, vlog_node_t v, type_mask_t mask)
{
   // Index of an associative array, see 1800-2023 section 7.8

   if (mask == TM_ERROR || (vlog_has_type(dim)
                            && is_dependent_type(vlog_type(dim))))
      return;

   const bool is_string = vlog_has_type(dim) && vlog_is_string(vlog_type(dim));

   if (vlog_is_array(v) || vlog_is_dynamic(v)
       || !(mask & (TM_INTEGRAL | TM_STRING))
       || (is_string && !(mask & TM_STRING))
       || (!is_string && only_string(mask)))
      error_at(vlog_loc(v), "value of type '%s' cannot be the index of an "
               "associative array with an index of type '%s'",
               vlog_is_array(v) || vlog_is_dynamic(v)
               ? "array" : type_mask_str(mask),
               !vlog_has_type(dim) ? "*"
               : type_mask_str(get_type_mask(vlog_type(dim))));
}

static type_mask_t vlog_check_bit_select(vlog_node_t v)
{
   const vlog_shape_t shape = vlog_shape_of(vlog_value(v));
   if (shape.decl != NULL && vlog_has_dynamic_dims(shape.decl)) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         vlog_node_t p = vlog_param(v, i), dim = vlog_shape_dim(shape, i);
         const type_mask_t mask = vlog_check_expr_or_array(p);
         if (dim != NULL && vlog_is_assoc_dim(dim))
            vlog_check_key(dim, p, mask);
      }
   }
   else {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         vlog_node_t p = vlog_param(v, i);
         const type_mask_t mask = vlog_check_expr_or_array(p);
         if (mask != TM_ERROR && (mask & TM_REAL)) {
            error_at(vlog_loc(p), "a real value cannot be used as an index");
            return TM_ERROR;
         }
         else if (mask != TM_ERROR && only_string(mask)) {
            error_at(vlog_loc(p), "a string cannot be used as an index");
            return TM_ERROR;
         }
      }
   }

   if (vlog_is_string_char(v))
      return TM(DT_BYTE);

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) == V_REF && vlog_has_ref(value)) {
      vlog_node_t decl = vlog_ref(value);
      if ((vlog_kind(decl) == V_LOCALPARAM || vlog_kind(decl) == V_PARAM_DECL)
          && vlog_ranges(decl) > 0)
         return get_type_mask(decl);   // Element of unpacked array
   }

   type_mask_t tmask = vlog_check_index(v);
   if (tmask == TM_ERROR)
      return TM_ERROR;

   const vlog_kind_t kind = vlog_kind(value);
   if ((kind == V_REF || kind == V_MEMBER_REF) && vlog_has_ref(value)
       && vlog_kind(vlog_ref(value)) != V_FUNC_DECL
       && vlog_kind(vlog_ref(value)) != V_SPECPARAM) {
      const int max = vlog_max_selects(value);
      if (max > 0 && vlog_params(v) > max) {
         error_at(vlog_loc(v), "too many index expressions for %pQ which has "
                  "%d dimension%s", vlog_ident(value), max,
                  max > 1 ? "s" : "");
         return TM_ERROR;
      }
   }

   return tmask;
}

static type_mask_t vlog_check_part_select(vlog_node_t v)
{
   if (vlog_subkind(v) == V_RANGE_CONST) {
      vlog_node_t left = vlog_left(v);
      vlog_check_expr(left);
   }

   vlog_node_t right = vlog_right(v);
   vlog_check_expr(right);

   if (vlog_assoc_dim(vlog_value(v)) != NULL) {
      error_at(vlog_loc(v), "an associative array does not have slices");
      return TM_ERROR;
   }

   return vlog_check_index(v);
}

static type_mask_t vlog_check_user_fcall(vlog_node_t v)
{
   const bool is_virtual =
      vlog_has_value(v) && vlog_is_virtual_ref(vlog_value(v));

   if (is_virtual) {
      if (vlog_check_expr(vlog_value(vlog_value(v))) == TM_ERROR)
         return TM_ERROR;
   }
   else if (vlog_has_value(v)) {
      // Hierarchical function name is resolved during elaboration
      vlog_check_hier_args(v);
      return vlog_check_expr(vlog_value(v));
   }

   vlog_node_t func = vlog_ref(v);
   if (vlog_kind(func) != V_FUNC_DECL) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "%pQ is not a function", vlog_ident(func));
      diag_hint(d, vlog_loc(func), "%pQ declared here", vlog_ident(func));
      diag_emit(d);
      return TM_ERROR;
   }

   if (!vlog_has_type(func)) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "void function %pQ cannot be used in an expression",
                  vlog_ident(func));
      diag_hint(d, vlog_loc(func), "%pQ declared here", vlog_ident(func));
      diag_emit(d);
      return TM_ERROR;
   }

   if (!vlog_check_call_args(v, func))
      return TM_ERROR;

   type_mask_t tmask = get_type_mask(func);

   // Per IEEE 1800-2023 section 11.2.1, a user-defined function call is a
   // constant expression when all its arguments are constant expressions.
   // Check if every actual parameter is constant.
   const int nparams = vlog_params(v);
   bool all_const = nparams > 0 && !is_virtual;
   for (int i = 0; i < nparams && all_const; i++) {
      type_mask_t pmask = vlog_check_expr_or_array(vlog_param(v, i));
      if (!(pmask & TM_CONST))
         all_const = false;
   }

   if (all_const)
      tmask |= TM_CONST;

   return tmask;
}

static bool vlog_check_no_stream(vlog_node_t v)
{
   // See 1800-2023 section 11.4.14

   if (vlog_kind(v) != V_STREAM)
      return true;

   error_at(vlog_loc(v), "a streaming concatenation must be converted with "
            "a cast before it can be an operand");
   return false;
}

static type_mask_t vlog_check_concat(vlog_node_t v)
{
   if (vlog_has_value(v)) {
      vlog_node_t repeat = vlog_value(v);
      vlog_check_expr(repeat);

      // A count which depends on parameters is checked later
      int64_t count;
      if (vlog_kind(repeat) == V_NUMBER && vlog_get_const(repeat, &count)
          && count < 0)
         error_at(vlog_loc(repeat), "the replication count cannot be "
                  "negative");
   }

   type_mask_t mask = TM_CONST | TM_STRING;
   bool is_string = false;
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      type_mask_t pmask = vlog_check_expr(p);
      is_string |= only_string(pmask);
      if (pmask != TM_ERROR
          && (pmask & (TM_STRUCT | TM_UNION | TM_REAL | TM_CHANDLE
                       | TM_CLASS)))
         error_at(vlog_loc(p), "value of type '%s' cannot be used in a "
                  "concatenation", type_mask_str(pmask));
      vlog_check_no_stream(p);
      mask &= pmask;
   }

   if (is_string)
      return TM_STRING | (mask & TM_CONST);   // See 1800-2023 section 11.4.12.2

   return TM(DT_LOGIC) | mask;
}

static type_mask_t vlog_check_stream(vlog_node_t v)
{
   if (vlog_has_value(v)) {
      vlog_node_t slice = vlog_value(v);
      vlog_check_expr(slice);

      int64_t size;
      if (vlog_kind(slice) == V_NUMBER
          && (!vlog_get_const(slice, &size) || size <= 0))
         error_at(vlog_loc(slice), "the slice size of a streaming "
                  "concatenation must be a positive integer");
   }

   type_mask_t mask = TM_CONST;
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      type_mask_t pmask = vlog_check_expr_or_array(p);
      if (pmask == TM_ERROR)
         continue;
      else if (!(pmask & (TM_INTEGRAL | TM_STRUCT)))
         error_at(vlog_loc(p), "value of type '%s' cannot be used in a "
                  "streaming concatenation", type_mask_str(pmask));
      else if (vlog_is_dynamic(p)
               || ((pmask & TM_STRUCT)
                   && vlog_has_handles(vlog_value_type(p))))
         error_at(vlog_loc(p), "sorry, dynamic arrays and queues are not "
                  "supported in a streaming concatenation");
      mask &= pmask;
   }

   return TM(DT_LOGIC) | mask;
}

static type_mask_t vlog_check_event(vlog_node_t v)
{
   vlog_node_t value = vlog_value(v);
   if (vlog_check_named_event(value)) {
      if (vlog_subkind(v) != V_EVENT_LEVEL)
         error_at(vlog_loc(value), "a named event does not have edges");
   }
   else {
      const type_mask_t mask = vlog_check_expr(value);
      if (vlog_subkind(v) != V_EVENT_LEVEL && only_string(mask))
         error_at(vlog_loc(value), "a string does not have edges");
      else if (vlog_subkind(v) != V_EVENT_LEVEL && (mask & TM_REAL)
               && mask != TM_ERROR)
         error_at(vlog_loc(value), "a real value does not have edges");
      else if (mask != TM_ERROR && (mask & TM_CHANDLE))
         error_at(vlog_loc(value), "a chandle cannot be used in an event "
                  "expression");
   }

   vlog_check_no_inc_dec(value);

   if (vlog_params(v) > 0)
      vlog_check_condition(vlog_param(v, 0));   // After "iff"

   return TM(DT_LOGIC);
}

static type_mask_t vlog_check_binary(vlog_node_t v)
{
   vlog_node_t left = vlog_left(v);
   vlog_node_t right = vlog_right(v);

   type_mask_t lmask = vlog_check_expr_or_array(left);
   type_mask_t rmask = vlog_check_expr_or_array(right);

   if (lmask == TM_ERROR || rmask == TM_ERROR)
      return TM_ERROR;   // Suppress cascading errors
   else if (!vlog_check_no_stream(left) || !vlog_check_no_stream(right))
      return TM_ERROR;

   const bool is_dynamic =
      vlog_is_dynamic(left) || vlog_is_dynamic(right);

   if (vlog_is_array(left) || vlog_is_array(right) || is_dynamic) {
      switch (vlog_subkind(v)) {
      case V_BINARY_LOG_EQ:
      case V_BINARY_LOG_NEQ:
      case V_BINARY_CASE_EQ:
      case V_BINARY_CASE_NEQ:
         if (is_dynamic)
            vlog_check_dynamic_types(left, right);
         else
            vlog_check_array_types(left, right, vlog_loc(v));
         return TM(DT_LOGIC) | (lmask & rmask & TM_CONST);
      default:
         error_at(vlog_loc(v), "an unpacked array cannot be an operand of "
                  "this operator");
         return TM_ERROR;
      }
   }

   switch (vlog_subkind(v)) {
   case V_BINARY_CASE_EQ:
   case V_BINARY_CASE_NEQ:
      // See 1800-2023 section 25.9
      if (((lmask | rmask) & TM_CLASS)
          && (vlog_is_virtual_type(vlog_value_type(left))
              || vlog_is_virtual_type(vlog_value_type(right))))
         rule_at(vlog_loc(v), "virtual interfaces should be compared with "
                 "== or !=");
      // Fall-through
   case V_BINARY_LOG_EQ:
   case V_BINARY_LOG_NEQ:
      if ((lmask & TM_CLASS) && lmask != TM_ERROR
          && vlog_bind_unbound(right, vlog_value_type(left)))
         return TM(DT_LOGIC);
      else if ((rmask & TM_CLASS) && rmask != TM_ERROR
               && vlog_bind_unbound(left, vlog_value_type(right)))
         return TM(DT_LOGIC);
      else if (vlog_is_null(left) && vlog_is_null(right)) {
         // Any type will do
         vlog_node_t type = vlog_new(V_DATA_TYPE);
         vlog_set_loc(type, vlog_loc(v));
         vlog_set_subkind(type, DT_CHANDLE);

         vlog_set_null_type(left, type);
         vlog_set_null_type(right, type);
         return TM(DT_LOGIC);
      }
      break;
   default:
      break;
   }

   if (only_string(lmask) || only_string(rmask)) {
      switch (vlog_subkind(v)) {
      case V_BINARY_LT:
      case V_BINARY_LEQ:
      case V_BINARY_GT:
      case V_BINARY_GEQ:
      case V_BINARY_LOG_EQ:
      case V_BINARY_LOG_NEQ:
      case V_BINARY_CASE_EQ:
      case V_BINARY_CASE_NEQ:
         vlog_check_same_type(left, lmask, right, rmask);
         return TM(DT_LOGIC) | (lmask & rmask & TM_CONST);
      default:
         error_at(vlog_loc(v), "a string cannot be an operand of this "
                  "operator");
         return TM_ERROR;
      }
   }

   if ((lmask & TM_REAL) && (rmask & TM_INTEGRAL))
      rmask |= TM_REAL;

   if ((rmask & TM_REAL) && (lmask & TM_INTEGRAL))
      lmask |= TM_REAL;

   if ((lmask & TM_INTEGRAL) && (rmask & TM_INTEGRAL)) {
      lmask |= TM_INTEGRAL;
      rmask |= TM_INTEGRAL;
   }

   if (vlog_kind(left) == V_NULL && (rmask & TM_QUEUE)) {
      vlog_set_type(left, vlog_get_type(right));
      lmask = rmask;
   }
   else if (vlog_kind(right) == V_NULL && (lmask & TM_QUEUE)) {
      vlog_set_type(right, vlog_get_type(left));
      rmask = lmask;
   }

   // See table 11-1 in 1800-2023 section 11.3 for allowed operand types
   type_mask_t allow = TM_ANY, result = lmask & rmask;
   switch (vlog_subkind(v)) {
   case V_BINARY_PLUS:
   case V_BINARY_MINUS:
   case V_BINARY_TIMES:
   case V_BINARY_DIVIDE:
   case V_BINARY_EXP:
      allow = TM_INTEGRAL | TM_REAL | TM_CONST;
      break;
   case V_BINARY_LOG_OR:
   case V_BINARY_LOG_AND:
      // An object handle is true if it is not null
      if (lmask & (TM_CLASS | TM_QUEUE))
         lmask |= TM_INTEGRAL;
      if (rmask & (TM_CLASS | TM_QUEUE))
         rmask |= TM_INTEGRAL;
      allow = TM_INTEGRAL | TM_REAL | TM_CONST;
      result = TM(DT_LOGIC) | (lmask & rmask & TM_CONST);
      break;
   case V_BINARY_LT:
   case V_BINARY_LEQ:
   case V_BINARY_GT:
   case V_BINARY_GEQ:
      allow = TM_ANY & ~(TM_STRUCT | TM_UNION | TM_CLASS | TM_CHANDLE);
      // Fall-through
   case V_BINARY_LOG_EQ:
   case V_BINARY_LOG_NEQ:
      result = TM(DT_LOGIC) | (lmask & rmask & TM_CONST);
      break;
   case V_BINARY_MOD:
   case V_BINARY_OR:
   case V_BINARY_AND:
   case V_BINARY_XOR:
   case V_BINARY_XNOR:
   case V_BINARY_NAND:
   case V_BINARY_NOR:
   case V_BINARY_SHIFT_LL:
   case V_BINARY_SHIFT_RL:
   case V_BINARY_SHIFT_LA:
   case V_BINARY_SHIFT_RA:
      allow = TM_INTEGRAL;
      break;
   case V_BINARY_WILD_EQ:
   case V_BINARY_WILD_NEQ:
      allow = TM_INTEGRAL;
      result = TM(DT_LOGIC) | (lmask & rmask & TM_CONST);
      break;
   case V_BINARY_CASE_EQ:
   case V_BINARY_CASE_NEQ:
      allow = TM_ANY & ~TM_REAL;
      result = TM(DT_BIT) | (lmask & rmask & TM_CONST);
      break;
   }

   if (lmask & rmask & allow) {
      if (vlog_subkind(v) == V_BINARY_LOG_OR
          || vlog_subkind(v) == V_BINARY_LOG_AND)
         return result;   // The types can be different

      vlog_node_t ltype = (lmask & TM_CLASS & ~TM_CONST)
         && vlog_kind(left) != V_NULL ? vlog_value_type(left) : NULL;
      vlog_node_t rtype = (rmask & TM_CLASS & ~TM_CONST)
         && vlog_kind(right) != V_NULL ? vlog_value_type(right) : NULL;
      if (ltype != NULL && rtype != NULL && vlog_kind(ltype) == V_CLASS_DECL
          && vlog_kind(rtype) == V_CLASS_DECL && vlog_is_derived(ltype, rtype))
         return result;

      if (vlog_kind(left) != V_NULL || (rmask & TM_CLASS))
         vlog_check_same_type(left, lmask, right, rmask);
      return result;
   }

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
   diag_printf(d, "invalid operands for binary expression");
   diag_hint(d, vlog_loc(v), "have '%s' and '%s'", type_mask_str(lmask),
             type_mask_str(rmask));
   diag_emit(d);

   return TM_ERROR;
}

static void vlog_check_inside_operand(vlog_node_t v, bool is_string,
                                      bool is_item)
{
   if (vlog_kind(v) == V_EMPTY)
      return;   // Bound given as $

   type_mask_t tmask =
      is_item ? vlog_check_expr_or_array(v) : vlog_check_expr(v);
   if (tmask == TM_ERROR)
      return;
   else if (is_string) {
      if (!(tmask & TM_STRING))
         error_at(vlog_loc(v), "value of type '%s' cannot be compared with a "
                  "string", type_mask_str(tmask));
   }
   else if (!(tmask & (TM_INTEGRAL | TM_REAL)))
      error_at(vlog_loc(v), "sorry, operands with this type are not supported "
               "in the inside operator");
}

static void vlog_check_inside_items(vlog_node_t v, bool is_string)
{
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) == V_VALUE_RANGE) {
         vlog_check_inside_operand(vlog_left(p), is_string, false);
         vlog_check_inside_operand(vlog_right(p), is_string, false);
      }
      else
         vlog_check_inside_operand(p, is_string, true);
   }
}

static type_mask_t vlog_check_inside(vlog_node_t v)
{
   const bool is_string = vlog_is_string(vlog_value(v));
   vlog_check_inside_operand(vlog_value(v), is_string, false);
   vlog_check_inside_items(v, is_string);
   return TM(DT_LOGIC);
}

static type_mask_t vlog_check_unary(vlog_node_t v)
{
   type_mask_t tmask = vlog_check_expr(vlog_value(v));

   if (!vlog_check_no_stream(vlog_value(v)))
      return TM_ERROR;

   // See table 11-1 in 1800-2023 section 11.3 for allowed operand types
   type_mask_t allow = TM_ANY, result = tmask;
   switch (vlog_subkind(v)) {
   case V_UNARY_BITNEG:
   case V_UNARY_AND:
   case V_UNARY_OR:
   case V_UNARY_NAND:
   case V_UNARY_NOR:
   case V_UNARY_XOR:
   case V_UNARY_XNOR:
      allow = TM_INTEGRAL | TM_CONST;
      break;
   case V_UNARY_IDENTITY:
   case V_UNARY_NEG:
      allow = TM_INTEGRAL | TM_REAL | TM_CONST;
      break;
   case V_UNARY_NOT:
      allow = TM_INTEGRAL | TM_REAL | TM_CLASS | TM_QUEUE | TM_CONST;
      if (tmask & (TM_REAL | TM_CLASS | TM_QUEUE))
         result = TM(DT_LOGIC) | (tmask & TM_CONST);
      break;
   }

   if (tmask == TM_ERROR)
      return TM_ERROR;
   else if ((tmask & allow) && !only_string(tmask))
      return result & ~TM_STRING;

   diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
   diag_printf(d, "invalid operands for unary expression");
   diag_hint(d, vlog_loc(v), "have '%s'", type_mask_str(tmask));
   diag_emit(d);

   return TM_ERROR;
}

static bool vlog_have_common_class(vlog_node_t left, vlog_node_t right)
{
   // True if objects of the classes of both expressions can be assigned to
   // a variable of the type of the conditional expression

   vlog_node_t ltype = vlog_value_type(left), rtype = vlog_value_type(right);
   if (ltype == NULL || rtype == NULL || vlog_kind(ltype) != V_CLASS_DECL
       || vlog_kind(rtype) != V_CLASS_DECL)
      return false;

   for (; ltype != NULL; ltype = vlog_base_class(ltype)) {
      if (vlog_is_derived(rtype, ltype))
         return true;
   }

   return false;
}

static void vlog_check_zero_replication(vlog_node_t v)
{
   // The value which is not selected is discarded before the counts are
   // checked with the values of parameters

   int64_t count;
   if (vlog_kind(v) == V_CONCAT && vlog_has_value(v)
       && vlog_kind(vlog_value(v)) == V_NUMBER
       && vlog_get_const(vlog_value(v), &count) && count == 0)
      rule_at(vlog_loc(v), "a replication count of zero gives an empty value");
}

static type_mask_t vlog_check_cond_expr(vlog_node_t v)
{
   type_mask_t vmask = vlog_check_condition(vlog_value(v));

   vlog_node_t left = vlog_left(v), right = vlog_right(v);
   type_mask_t lmask = vlog_check_expr_or_array(left);
   type_mask_t rmask = vlog_check_expr_or_array(right);

   vlog_check_zero_replication(left);
   vlog_check_zero_replication(right);

   if (!vlog_check_no_stream(left) || !vlog_check_no_stream(right))
      return TM_ERROR;
   else if (lmask == TM_ERROR || rmask == TM_ERROR) {
      if (vlog_is_array(v))
         return TM_ERROR;
   }
   else if (vlog_is_array(v)
            || ((lmask | rmask) & (TM_STRUCT | TM_CLASS | TM_CHANDLE))
            || vlog_is_dynamic(left) || vlog_is_dynamic(right)) {
      if (!vlog_have_common_class(left, right))
         vlog_check_same_type(left, lmask, right, rmask);
      return lmask & (rmask | ~TM_CONST) & (vmask | ~TM_CONST);
   }
   else if (only_string(lmask) || only_string(rmask)) {
      vlog_check_same_type(left, lmask, right, rmask);
      return TM_STRING | (vmask & lmask & rmask & TM_CONST);
   }

   return TM_INTEGRAL | (lmask & rmask & TM_STRING) | (vmask & lmask & rmask & TM_CONST);
}

static type_mask_t vlog_check_type_query(vlog_node_t v)
{
   int max = 2;
   switch (vlog_subkind(v)) {
   case V_SYSTF_TYPE_MATCH:
      return TM_INTEGRAL | TM_CONST;
   case V_SYSTF_BITS:
   case V_SYSTF_DIMENSIONS:
   case V_SYSTF_UNPACKED_DIMENSIONS:
   case V_SYSTF_TYPENAME:
      max = 1;
      break;
   default:
      break;
   }

   const int nparams = vlog_params(v);
   if (nparams < 1 || nparams > max) {
      error_at(vlog_loc(v), "system function %pQ takes one%s argument%s",
               vlog_ident(v), max > 1 ? " or two" : "", max > 1 ? "s" : "");
      return TM_ERROR;
   }
   else if (nparams > 1)
      vlog_check_expr(vlog_param(v, 1));

   vlog_node_t p = vlog_param(v, 0);
   type_mask_t mask =
      is_data_type(p) ? get_type_mask(p) : vlog_check_expr_or_array(p);

   if (mask == TM_ERROR)
      return TM_ERROR;

   if (vlog_subkind(v) == V_SYSTF_BITS && vlog_kind(p) == V_REAL)
      rule_at(vlog_loc(p), "the argument of $bits should not be a real value");

   if (vlog_subkind(v) == V_SYSTF_TYPENAME)
      return TM(DT_LOGIC) | TM_STRING | TM_CONST;
   else if (!is_data_type(p) && vlog_kind(p) != V_STRING
            && vlog_is_string(p) && nparams == 1)
      return TM_INTEGRAL;   // Depends on the value
   else if (max > 1 && vlog_assoc_dim(p) != NULL
            && vlog_subkind(v) != V_SYSTF_SIZE) {
      error_at(vlog_loc(p), "sorry, system function %pQ is not supported for "
               "an associative array", vlog_ident(v));
      return TM_ERROR;
   }
   else if (vlog_is_dynamic(p) && max > 1)
      return TM_INTEGRAL;   // Same for the bounds of a dynamic array
   else if (vlog_is_dynamic(p) && vlog_subkind(v) == V_SYSTF_BITS)
      return TM_INTEGRAL;
   else if (vlog_is_dynamic(p) && vlog_type_query(v, &(int64_t){0}))
      return TM_INTEGRAL;   // The elements can have any type

   const type_mask_t allow =
      TM_INTEGRAL | TM_REAL | TM_STRUCT | TM_UNION | TM_CONST;
   if (only_string(mask) || !(mask & allow)) {
      error_at(vlog_loc(v), "sorry, %pQ is not supported for this type",
               vlog_ident(v));
      return TM_ERROR;
   }

   return TM_INTEGRAL | TM_CONST;
}

static type_mask_t vlog_check_cast_call(vlog_node_t v)
{
   // See 1800-2023 section 6.24.2

   if (vlog_params(v) != 2) {
      error_at(vlog_loc(v), "$cast takes two arguments");
      return TM_ERROR;
   }

   vlog_node_t target = vlog_param(v, 0), value = vlog_param(v, 1);

   type_mask_t tmask = vlog_check_expr(target);
   vlog_check_variable_lvalue(target, target);
   vlog_check_not_this(target);

   type_mask_t vmask = vlog_check_expr(value);

   if (tmask == TM_ERROR || vmask == TM_ERROR)
      return TM_ERROR;

   vlog_node_t type = vlog_value_type(target);
   const bool is_object = type != NULL && vlog_kind(type) == V_CLASS_DECL;
   if (is_object || (vmask & TM_CLASS & ~TM_CONST)) {
      vlog_node_t from = vlog_value_type(value);

      if (vlog_kind(value) == V_NULL && is_object)
         vlog_set_type(value, type);
      else if (vlog_is_virtual_type(type) || vlog_is_virtual_type(from)) {
         error_at(vlog_loc(v), "sorry, $cast is not supported with a virtual "
                  "interface");
         return TM_ERROR;
      }
      else if (!is_object || from == NULL || vlog_kind(from) != V_CLASS_DECL) {
         error_at(vlog_loc(v), "$cast between an object of a class and "
                  "another type is not possible");
         return TM_ERROR;
      }
   }

   return TM(DT_INT);
}

static void vlog_check_known_systf(vlog_node_t v)
{
   ident_t name = vlog_ident(v);
   if (vlog_subkind(v) == V_SYSTF_NONE && !vpi_is_systf(name)
       && !icmp(name, "$exit"))
      warn_at(vlog_loc(v), "system task or function %pQ is not supported "
              "unless it is provided by a VPI plugin", name);
}

static type_mask_t vlog_check_sys_fcall(vlog_node_t v)
{
   if (vlog_is_type_query(vlog_subkind(v)))
      return vlog_check_type_query(v);
   else if (vlog_subkind(v) == V_SYSTF_CAST)
      return vlog_check_cast_call(v);

   vlog_check_known_systf(v);

   type_mask_t mask = vlog_check_params(v);

   if (icmp(vlog_ident(v), "$sformatf"))
      return TM_INTEGRAL | TM_STRING;   // Also allowed without a cast
   else if (vlog_subkind(v) != V_SYSTF_NONE) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         vlog_node_t p = vlog_param(v, i);
         if (vlog_is_string(p)) {
            error_at(vlog_loc(p), "argument of system function %pQ cannot be "
                     "a string", vlog_ident(v));
            return TM_ERROR;
         }
      }
   }

   // See 1800-2023 section 11.2.1 for list of constant system functions
   switch (vlog_subkind(v)) {
   case V_SYSTF_SIGNED:
   case V_SYSTF_UNSIGNED:
      if (vlog_params(v) == 1 && vlog_is_real(vlog_param(v, 0))) {
         error_at(vlog_loc(v), "argument of system function %pQ cannot be "
                  "real", vlog_ident(v));
         return TM_ERROR;
      }
      // Fall-through
   case V_SYSTF_CLOG2:
   case V_SYSTF_RTOI:
   case V_SYSTF_FLOOR:
      return TM_INTEGRAL | (TM_CONST & mask);
   case V_SYSTF_COUNTBITS:
      if (vlog_params(v) < 2) {
         error_at(vlog_loc(v), "system function %pQ takes at least two "
                  "arguments", vlog_ident(v));
         return TM_ERROR;
      }
      // Fall-through
   case V_SYSTF_ISUNKNOWN:
   case V_SYSTF_COUNTONES:
   case V_SYSTF_ONEHOT:
   case V_SYSTF_ONEHOT0:
      if (vlog_subkind(v) != V_SYSTF_COUNTBITS && vlog_params(v) != 1) {
         error_at(vlog_loc(v), "system function %pQ takes one argument",
                  vlog_ident(v));
         return TM_ERROR;
      }
      else if (vlog_is_real(vlog_param(v, 0))) {
         error_at(vlog_loc(v), "argument of system function %pQ cannot be "
                  "real", vlog_ident(v));
         return TM_ERROR;
      }
      return TM_INTEGRAL | (TM_CONST & mask);
   case V_SYSTF_SQRT:
   case V_SYSTF_CEIL:
      return TM_REAL | (TM_CONST & mask);
   default:
      return TM_INTEGRAL;
   }
}

static void vlog_check_sys_tcall(vlog_node_t v)
{
   if (vlog_subkind(v) == V_SYSTF_CAST)
      vlog_check_cast_call(v);
   else if (vlog_subkind(v) != V_SYSTF_ASSERT_CONTROL) {
      vlog_check_known_systf(v);
      vlog_check_params(v);
   }
}

static type_mask_t vlog_check_class_new(vlog_node_t v)
{
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      vlog_check_expr(vlog_param(v, i));

   if (vlog_has_type(v) && vlog_is_queue(v)) {
      if (nparams > 1)
         error_at(vlog_loc(v), "too many arguments for method 'new'");

      return get_type_mask(vlog_type(v));
   }

   return TM_CLASS;
}

static type_mask_t vlog_check_dynamic_new(vlog_node_t v)
{
   vlog_check_expr(vlog_left(v));

   vlog_node_t def = vlog_dynamic_default(v);
   if (def != NULL) {
      type_mask_t mask = vlog_check_expr_or_array(def);
      if (mask != TM_ERROR && vlog_has_type(v) && vlog_is_dynamic(v))
         vlog_check_argument(vlog_element_type(vlog_type(v), 0), def, mask);
   }
   else if (vlog_has_value(v)) {
      vlog_node_t value = vlog_value(v);
      type_mask_t mask = vlog_check_expr_or_array(value);
      if (mask != TM_ERROR)
         vlog_check_dynamic_types(v, value);
   }

   if (!vlog_has_type(v) || !vlog_is_dynamic(v)
       || vlog_subkind(vlog_shape_dim(vlog_shape_of(v), 0)) != V_DIM_UNSIZED) {
      error_at(vlog_loc(v), "a dynamic array can only be created for a "
               "variable which is a dynamic array");
      return TM_ERROR;
   }

   return get_type_mask(vlog_type(v));
}

static type_mask_t vlog_check_op_assign(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v), value = vlog_value(v);

   if (vlog_kind(target) == V_STREAM) {
      error_at(vlog_loc(target), "sorry, a streaming concatenation cannot be "
               "the target of an assignment in an expression");
      return TM_ERROR;
   }

   type_mask_t tmask = vlog_check_expr(target);

   vlog_check_variable_lvalue(target, target);

   if (vlog_subkind(v) == V_ASSIGN_EQUALS) {
      // Only allowed as an expression
      type_mask_t vmask = vlog_check_expr_or_array(value);
      vlog_check_same_type(target, tmask, value, vmask);
      return tmask;
   }

   vlog_check_assign_op_target(v);

   type_mask_t vmask = vlog_check_expr(value);

   switch (vlog_subkind(v)) {
   case V_ASSIGN_PLUS:
   case V_ASSIGN_MINUS:
   case V_ASSIGN_TIMES:
   case V_ASSIGN_DIVIDE:
      break;
   default:
      // See table 11-1 in 1800-2023 section 11.3
      if (tmask != TM_ERROR && vmask != TM_ERROR && ((tmask | vmask) & TM_REAL))
         error_at(vlog_loc(v), "the operands of this assignment operator "
                  "cannot have real type");
   }

   return tmask;
}

static type_mask_t vlog_check_prefix_postfix(vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);
   type_mask_t tmask = vlog_check_expr(target);

   vlog_check_variable_lvalue(target, target);
   vlog_check_assign_op_target(v);

   return tmask;
}

static type_mask_t vlog_check_min_typ_max(vlog_node_t v)
{
   vlog_check_expr(vlog_left(v));
   vlog_check_expr(vlog_right(v));
   return vlog_check_expr(vlog_value(v));
}

static type_mask_t vlog_check_dynamic_pattern(vlog_node_t v)
{
   // Assignment pattern or concatenation for a dynamic array or a queue

   vlog_node_t dt = vlog_type(v), elem = vlog_element_type(dt, 0);
   vlog_node_t key = vlog_assoc_dim(dt);
   const type_mask_t emask = get_type_mask(elem);
   type_mask_t cmask = TM_CONST;

   if (vlog_has_value(v))
      vlog_check_expr(vlog_value(v));   // Number of replications

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      vlog_node_t right = vlog_right(item);
      type_mask_t rmask = vlog_check_expr_or_array(right);
      cmask &= rmask;

      if (key != NULL) {
         if (!vlog_has_left(item))
            ;
         else if (vlog_kind(vlog_left(item)) == V_EMPTY) {
            error_at(vlog_loc(item), "each element in the assignment pattern "
                     "of an associative array must have an index");
            continue;
         }
         else
            vlog_check_key(key, vlog_left(item),
                           vlog_check_expr_or_array(vlog_left(item)));

         if (rmask != TM_ERROR)
            vlog_check_argument(elem, right, rmask);
      }
      else if (!vlog_has_left(item) || vlog_kind(vlog_left(item)) != V_EMPTY)
         error_at(vlog_loc(item), "the elements of a dynamic array or queue "
                  "can only be given by position");
      else if (rmask == TM_ERROR)
         continue;
      else if (vlog_is_spread(dt, right))
         vlog_check_dynamic_types(v, right);
      else
         vlog_check_argument(elem, right, rmask);
   }

   return emask == TM_ERROR ? TM_ERROR : emask | cmask;
}

static type_mask_t vlog_check_assoc_method(vlog_node_t v)
{
   // Methods with an index as the argument, see 1800-2023 section 7.9

   vlog_node_t dim = vlog_assoc_dim(vlog_value(v)), p = vlog_param(v, 0);
   const type_mask_t mask = vlog_check_expr_or_array(p);

   vlog_check_key(dim, p, mask);

   switch (vlog_subkind(v)) {
   case V_METHOD_ASSOC_DELETE:
      return TM_EMPTY;
   case V_METHOD_ASSOC_EXISTS:
      break;
   default:
      if (mask != TM_ERROR) {
         vlog_check_variable_lvalue(p, p);

         // A vector can be converted to a string but the reverse is
         // probably a mistake
         if (vlog_is_string(p) != vlog_is_string(vlog_type(dim)))
            error_at(vlog_loc(p), "the argument for method %pQ must have the "
                     "type of the index", vlog_ident(v));
      }
      break;
   }

   return TM(DT_INT);
}

static type_mask_t vlog_check_array_method(vlog_node_t v, bool is_stmt)
{
   // Methods of arrays, see 1800-2023 sections 7.10 and 7.12

   vlog_node_t value = vlog_value(v);
   const type_mask_t vmask = vlog_check_expr_or_array(value);
   const vlog_method_t method = vlog_subkind(v);

   if (vmask == TM_ERROR || method == V_METHOD_USER)
      return TM_ERROR;   // Was an earlier error

   if (vlog_is_array_update(v)) {
      vlog_check_variable_lvalue(value, value);

      if (!is_stmt && !vlog_has_type(v)) {
         error_at(vlog_loc(v), "method %pQ does not return a value and cannot "
                  "be used in an expression", vlog_ident(v));
         return TM_ERROR;
      }
   }

   vlog_node_t elem = vlog_array_elem_type(value);
   if (elem == NULL)
      return TM_ERROR;

   if (method >= V_METHOD_ASSOC_EXISTS && method <= V_METHOD_ASSOC_PREV)
      return vlog_check_assoc_method(v);

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      const type_mask_t pmask = vlog_check_expr_or_array(p);
      const bool is_index =
         method == V_METHOD_ARRAY_REMOVE
         || (method == V_METHOD_ARRAY_INSERT && i == 0);

      if (pmask == TM_ERROR)
         continue;
      else if (!is_index)
         vlog_check_argument(elem, p, pmask);
      else if (!(pmask & TM_INTEGRAL) || vlog_is_array(p)
               || vlog_is_dynamic(p))
         error_at(vlog_loc(p), "the index for method %pQ must be an integral "
                  "value", vlog_ident(v));
   }

   type_mask_t kmask;
   bool is_simple;
   if (vlog_has_left(v)) {
      kmask = vlog_check_expr(vlog_left(v));
      is_simple = true;
      vlog_check_no_inc_dec(vlog_left(v));
   }
   else {
      kmask = get_type_mask(elem);
      is_simple = !vlog_is_array(elem) && !vlog_is_dynamic(elem);
   }

   type_mask_t allow = TM_ANY;
   switch (method) {
   case V_METHOD_ARRAY_AND:
   case V_METHOD_ARRAY_OR:
   case V_METHOD_ARRAY_XOR:
   case V_METHOD_ARRAY_FIND:
   case V_METHOD_ARRAY_FIND_INDEX:
   case V_METHOD_ARRAY_FIND_FIRST:
   case V_METHOD_ARRAY_FIND_FIRST_INDEX:
   case V_METHOD_ARRAY_FIND_LAST:
   case V_METHOD_ARRAY_FIND_LAST_INDEX:
      allow = TM_INTEGRAL;
      break;
   case V_METHOD_ARRAY_SUM:
   case V_METHOD_ARRAY_PRODUCT:
      allow = TM_INTEGRAL | TM_REAL;
      break;
   case V_METHOD_ARRAY_MIN:
   case V_METHOD_ARRAY_MAX:
   case V_METHOD_ARRAY_SORT:
   case V_METHOD_ARRAY_RSORT:
   case V_METHOD_ARRAY_UNIQUE:
   case V_METHOD_ARRAY_UNIQUE_INDEX:
      allow = TM_INTEGRAL | TM_REAL | TM_STRING;
      break;
   default:
      is_simple = true;
      break;
   }

   if (kmask == TM_ERROR)
      return TM_ERROR;
   else if (!is_simple || !(kmask & allow)
            || (allow != TM_ANY && !(allow & TM_STRING)
                && only_string(kmask))) {
      if (vlog_has_left(v))
         error_at(vlog_loc(v), "method %pQ cannot be used with an expression "
                  "of type '%s'", vlog_ident(v), type_mask_str(kmask));
      else
         error_at(vlog_loc(v), "method %pQ of an array with elements of this "
                  "type needs a with clause", vlog_ident(v));
      return TM_ERROR;
   }

   if (vlog_has_type(v))
      return get_type_mask(vlog_type(v));
   else
      return kmask & ~TM_CONST;
}

static void vlog_check_pattern_keys(vlog_node_t v)
{
   // Each key and the default can be given once, see 1800-2023 section
   // 10.9.  The last one of several type keys is used.

   const int nparams = vlog_params(v);
   for (int i = 1; i < nparams && i < 1024; i++) {
      vlog_node_t item = vlog_param(v, i), key = NULL;
      if (vlog_has_left(item)) {
         key = vlog_left(item);
         if (vlog_kind(key) == V_EMPTY)
            return;   // Without keys
         else if (vlog_kind(key) != V_NUMBER
                  && (vlog_kind(key) != V_REF || !vlog_has_ref(key)))
            continue;
      }

      for (int j = 0; j < i; j++) {
         vlog_node_t prev = vlog_param(v, j);
         if (vlog_has_left(prev) != (key != NULL))
            continue;
         else if (key != NULL && !vlog_equal_node(key, vlog_left(prev)))
            continue;

         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(vlog_right(item)));
         diag_printf(d, "assignment pattern has more than one value for %s",
                     key == NULL ? "default" : "the same key");
         diag_hint(d, vlog_loc(vlog_right(prev)), "the other value is here");
         diag_emit(d);
         return;
      }
   }
}

static type_mask_t vlog_check_pattern_expr(vlog_node_t v)
{
   if (!vlog_has_type(v))
      return TM_ERROR;

   vlog_node_t dt = vlog_type(v);
   if (is_dependent_type(dt)) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++)
         vlog_check_expr(vlog_right(vlog_param(v, i)));

      return TM_ERROR;
   }

   if (vlog_is_dynamic(dt))
      return vlog_check_dynamic_pattern(v);

   switch (vlog_kind(dt)) {
   case V_STRUCT_DECL:
      break;
   case V_TYPE_DECL:
      if (vlog_has_dynamic_dims(dt))
         break;
      // Fall-through
   case V_DATA_TYPE:
      if (vlog_kind(dt) == V_DATA_TYPE && vlog_ranges(dt) > 0)
         break;
      // Fall-through
   default:
      error_at(vlog_loc(v), "the type of an assignment pattern must be a "
               "structure or array");
      return TM_ERROR;
   }

   type_mask_t cmask = TM_CONST;

   if (vlog_has_value(v))
      vlog_check_expr(vlog_value(v));   // Number of replications

   if (vlog_is_array(v) && !vlog_has_type(dt) && !vlog_is_real(dt)
       && !(TM(vlog_subkind(dt)) & (TM_INTEGRAL | TM_STRING))) {
      error_at(vlog_loc(v), "sorry, assignment patterns for arrays with "
               "elements of this type are not supported");
      return TM_ERROR;
   }

   vlog_check_pattern_keys(v);

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      const bool type_key =
         vlog_has_left(item) && is_data_type(vlog_left(item));
      if (vlog_kind(dt) == V_DATA_TYPE && vlog_has_left(item) && !type_key)
         vlog_check_expr(vlog_left(item));

      vlog_node_t right = vlog_right(item);
      type_mask_t rmask = vlog_check_expr_or_array(right);
      cmask &= rmask;

      if (rmask == TM_ERROR || !vlog_has_left(item))
         continue;   // The default value may apply to nested elements

      if (vlog_kind(vlog_left(item)) == V_EMPTY
          && vlog_kind(dt) != V_STRUCT_DECL && vlog_is_spread(dt, right)) {
         vlog_check_dynamic_types(dt, right);   // Inserts all its elements
         continue;
      }

      // Type of the element or member with this value
      vlog_node_t elem = NULL;
      if (type_key && is_dependent_type(vlog_left(item)))
         continue;   // Checked in each instance
      else if (type_key)
         elem = vlog_value_type(vlog_left(item));
      else if (vlog_kind(dt) != V_STRUCT_DECL)
         elem = vlog_element_type(dt, 0);
      else if (vlog_kind(vlog_left(item)) == V_REF)
         elem = vlog_has_ref(vlog_left(item)) ? vlog_ref(vlog_left(item)) : NULL;
      else if (vlog_kind(vlog_left(item)) != V_EMPTY) {
         error_at(vlog_loc(vlog_left(item)), "key of an assignment pattern "
                  "for a structure must be the name of a member or a type");
         continue;
      }
      else if (!vlog_has_value(v))
         elem = vlog_element_type(dt, i);

      if (elem != NULL)
         vlog_check_argument(elem, right, rmask);
      else if (vlog_is_array(right) || (rmask & TM_STRUCT))
         error_at(vlog_loc(right), "value is not compatible with the element "
                  "of the assignment pattern");
   }

   return get_type_mask(dt) | cmask;
}

static type_mask_t vlog_check_cast(vlog_node_t v)
{
   if (vlog_subkind(v) == V_CAST_PATTERN) {
      // Any type can be the argument of the %p format specifier
      if (vlog_check_expr_or_array(vlog_value(v)) == TM_ERROR)
         return TM_ERROR;

      return TM_STRING;
   }

   type_mask_t vmask = vlog_check_expr(vlog_value(v));

   type_mask_t tmask = TM(DT_LOGIC);
   if (vlog_subkind(v) == V_CAST_WIDTH)
      vlog_check_expr(vlog_left(v));
   else
      tmask = get_type_mask(vlog_type(v));

   if (vmask == TM_ERROR || tmask == TM_ERROR)
      return TM_ERROR;

   const type_mask_t allow = TM_INTEGRAL | TM_REAL | TM_STRING;
   const bool real_string =
      ((tmask & TM_REAL) && only_string(vmask))
      || (only_string(tmask) && !(vmask & (TM_INTEGRAL | TM_STRING)));
   if (!(tmask & allow) || !(vmask & allow) || real_string) {
      error_at(vlog_loc(v), "cannot cast value of type '%s' to '%s'",
               type_mask_str(vmask), type_mask_str(tmask));
      return TM_ERROR;
   }

   return tmask | (vmask & TM_CONST);
}

static type_mask_t vlog_check_expr(vlog_node_t v)
{
   type_mask_t tmask = vlog_check_expr_or_array(v);

   if (tmask != TM_ERROR && vlog_is_array(v)) {
      error_at(vlog_loc(v), "sorry, an unpacked array cannot be used as a "
               "whole here");
      return TM_ERROR;
   }
   else if (tmask != TM_ERROR && vlog_is_dynamic(v)) {
      error_at(vlog_loc(v), "sorry, a dynamic array cannot be used as a "
               "whole here");
      return TM_ERROR;
   }

   return tmask;
}

static type_mask_t vlog_check_string_method(vlog_node_t v)
{
   // See 1800-2023 section 6.16

   type_mask_t mask = vlog_check_expr(vlog_value(v));
   type_mask_t result = TM_STRING, arg = TM_INTEGRAL;
   int nargs = 0;
   switch (vlog_subkind(v)) {
   case V_METHOD_STRING_LEN:
      result = TM(DT_INT);
      break;
   case V_METHOD_STRING_GETC:
      result = TM(DT_BYTE);
      nargs = 1;
      break;
   case V_METHOD_STRING_COMPARE:
   case V_METHOD_STRING_ICOMPARE:
      result = TM(DT_INT);
      nargs = 1;
      arg = TM_STRING;
      break;
   case V_METHOD_STRING_ATOI:
   case V_METHOD_STRING_ATOHEX:
   case V_METHOD_STRING_ATOOCT:
   case V_METHOD_STRING_ATOBIN:
      result = TM(DT_INTEGER);
      break;
   case V_METHOD_STRING_ATOREAL:
      result = TM_REAL;
      break;
   case V_METHOD_STRING_PUTC:
   case V_METHOD_STRING_SUBSTR:
      nargs = 2;
      break;
   case V_METHOD_STRING_ITOA:
   case V_METHOD_STRING_HEXTOA:
   case V_METHOD_STRING_OCTTOA:
   case V_METHOD_STRING_BINTOA:
   case V_METHOD_STRING_REALTOA:
      nargs = 1;
      arg |= TM_REAL;
      break;
   default:
      break;
   }

   const int nparams = vlog_params(v);
   if (nparams != nargs) {
      error_at(vlog_loc(v), "expected %d argument%s for method %pQ but have "
               "%d", nargs, nargs == 1 ? "" : "s", vlog_ident(v), nparams);
      return TM_ERROR;
   }

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      type_mask_t pmask = vlog_check_expr(p);
      if (pmask != TM_ERROR && !(pmask & arg))
         error_at(vlog_loc(p), "argument of method %pQ cannot have type '%s'",
                  vlog_ident(v), type_mask_str(pmask));
      mask &= pmask;
   }

   return mask == TM_ERROR ? TM_ERROR : result | (mask & TM_CONST);
}

static bool vlog_check_message(vlog_node_t v, type_mask_t mask)
{
   if (mask == TM_ERROR)
      return false;

   vlog_node_t type = (mask & TM_STRUCT) ? vlog_value_type(v) : NULL;

   if (vlog_is_array(v) || vlog_is_dynamic(v)
       || (type != NULL && vlog_has_handles(type))
       || !(mask & (TM_INTEGRAL | TM_REAL | TM_STRING | TM_STRUCT | TM_QUEUE
                    | TM_CLASS))) {
      error_at(vlog_loc(v), "sorry, messages with this type are not "
               "supported");
      return false;
   }

   return true;
}

static type_mask_t vlog_check_queue_method(vlog_node_t v, bool is_stmt)
{
   // Methods of semaphores and mailboxes, see 1800-2023 section 15

   const vlog_method_t method = vlog_subkind(v);
   if (!is_stmt && (vlog_is_blocking_method(v) || method == V_METHOD_KEY_PUT)) {
      error_at(vlog_loc(v), "method %pQ does not return a value and cannot "
               "be used in an expression", vlog_ident(v));
      return TM_ERROR;
   }

   if (method != V_METHOD_PROCESS_SELF)
      vlog_check_expr(vlog_value(v));

   int min = 1, max = 1;
   switch (method) {
   case V_METHOD_PROCESS_SELF:
   case V_METHOD_PROCESS_STATUS:
   case V_METHOD_PROCESS_KILL:
   case V_METHOD_PROCESS_AWAIT:
      min = max = 0;
      break;
   case V_METHOD_KEY_GET:
   case V_METHOD_KEY_TRY_GET:
   case V_METHOD_KEY_PUT:
      min = 0;
      break;
   case V_METHOD_QUEUE_NUM:
      min = max = 0;
      break;
   default:
      break;
   }

   const int nparams = vlog_params(v);
   if (nparams < min || nparams > max) {
      error_at(vlog_loc(v), "wrong number of arguments for method %pQ",
               vlog_ident(v));
      return TM_ERROR;
   }
   else if (method == V_METHOD_PROCESS_SELF)
      return TM(DT_PROCESS);
   else if (nparams == 0)
      return TM(DT_INT);

   vlog_node_t p = vlog_param(v, 0);
   type_mask_t mask = vlog_check_expr_or_array(p);

   if (max == 1 && min == 0) {
      if (mask != TM_ERROR && !(mask & (TM_INTEGRAL | TM_REAL)))
         error_at(vlog_loc(p), "argument of method %pQ cannot have type '%s'",
                  vlog_ident(v), type_mask_str(mask));
      return TM(DT_INT);
   }

   if (vlog_method_target(v) != NULL)
      vlog_check_variable_lvalue(p, p);

   vlog_node_t type = vlog_get_type(vlog_value(v));
   if (type != NULL && vlog_has_value(type)) {
      vlog_node_t message = vlog_value(type);
      type_mask_t message_mask = get_type_mask(message);
      if (mask == TM_ERROR || vlog_check_message(p, message_mask))
         vlog_check_same_type(message, message_mask, p, mask);
   }
   else
      vlog_check_message(p, mask);

   return TM(DT_INT);
}

static type_mask_t vlog_check_method_call(vlog_node_t v)
{
   if (vlog_is_queue_method(v))
      return vlog_check_queue_method(v, false);

   if (vlog_subkind(v) == V_METHOD_EVENT_TRIGGERED) {
      vlog_node_t event = vlog_value(v);
      if (vlog_params(v) > 0)
         error_at(vlog_loc(v), "too many arguments for method %pQ",
                  vlog_ident(v));

      // Hierarchical names are resolved during elaboration
      if (!vlog_check_named_event(event))
         vlog_check_expr(event);

      return TM(DT_BIT);
   }

   const vlog_method_t method = vlog_subkind(v);
   if (vlog_is_string_update(v)) {
      error_at(vlog_loc(v), "method %pQ does not return a value and cannot "
               "be used in an expression", vlog_ident(v));
      return TM_ERROR;
   }
   else if (method >= V_METHOD_STRING_LEN)
      return vlog_check_string_method(v);

   type_mask_t mask = vlog_check_expr(vlog_value(v));
   if (mask == TM_ERROR)
      return TM_ERROR;

   vlog_node_t type = vlog_get_type(vlog_value(v));
   if (type != NULL && vlog_kind(type) != V_ENUM_DECL
       && !is_dependent_type(type)) {
      // Was a type parameter when the name of the method was resolved
      error_at(vlog_loc(v), "a value which is not an enumeration has no "
               "method named %pQ", vlog_ident(v));
      return TM_ERROR;
   }

   const bool has_step =
      method == V_METHOD_ENUM_NEXT || method == V_METHOD_ENUM_PREV;

   const int nparams = vlog_params(v);
   if (nparams > (has_step ? 1 : 0)) {
      error_at(vlog_loc(v), "too many arguments for method %pQ",
               vlog_ident(v));
      return TM_ERROR;
   }
   else if (nparams > 0)
      mask &= vlog_check_expr(vlog_param(v, 0));

   switch (method) {
   case V_METHOD_ENUM_FIRST:
   case V_METHOD_ENUM_LAST:
      return TM_ENUM | TM_CONST;
   case V_METHOD_ENUM_NEXT:
   case V_METHOD_ENUM_PREV:
      return TM_ENUM | (mask & TM_CONST);
   case V_METHOD_ENUM_NUM:
      return TM_INTEGRAL | TM_CONST;
   case V_METHOD_ENUM_NAME:
      return TM(DT_LOGIC) | TM_STRING | (mask & TM_CONST);
   default:
      return TM_ERROR;   // Was an earlier error
   }
}

static type_mask_t vlog_check_expr_or_array(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_USER_TCALL:
      error_at(vlog_loc(v), "task %pQ cannot be called in an expression",
               vlog_ident(v));
      return TM_ERROR;
   case V_METHOD_CALL:
      return vlog_check_method_call(v);
   case V_ARRAY_METHOD:
      return vlog_check_array_method(v, false);
   case V_BINARY:
      return vlog_check_binary(v);
   case V_UNARY:
      return vlog_check_unary(v);
   case V_COND_EXPR:
      return vlog_check_cond_expr(v);
   case V_MIN_TYP_MAX:
      return vlog_check_min_typ_max(v);
   case V_SYS_FCALL:
      return vlog_check_sys_fcall(v);
   case V_USER_FCALL:
      return vlog_check_user_fcall(v);
   case V_REF:
      return vlog_check_ref(v);
   case V_MOD_REF:
      if (vlog_check_mod_ref(v) != TM_ERROR)
         error_at(vlog_loc(v), "%pQ is an instance and cannot be used in an "
                  "expression", vlog_ident(v));
      return TM_ERROR;
   case V_HIER_REF:
      return vlog_check_hier_ref(v);
   case V_MEMBER_REF:
      return vlog_check_member_ref(v);
   case V_BIT_SELECT:
      return vlog_check_bit_select(v);
   case V_PART_SELECT:
      return vlog_check_part_select(v);
   case V_EVENT:
      return vlog_check_event(v);
   case V_CLASS_NEW:
      return vlog_check_class_new(v);
   case V_DYNAMIC_NEW:
      return vlog_check_dynamic_new(v);
   case V_CONCAT:
      return vlog_check_concat(v);
   case V_STREAM:
      return vlog_check_stream(v);
   case V_PREFIX:
   case V_POSTFIX:
      return vlog_check_prefix_postfix(v);
   case V_OP_ASSIGN:
      return vlog_check_op_assign(v);
   case V_INSIDE:
      return vlog_check_inside(v);
   case V_PATTERN_EXPR:
      return vlog_check_pattern_expr(v);
   case V_CAST:
      return vlog_check_cast(v);
   case V_NUMBER:
   case V_STRENGTH:
      return TM_INTEGRAL | TM_CONST;
   case V_REAL:
      return TM_REAL | TM_CONST;
   case V_STRING:
      return TM(DT_LOGIC) | TM_STRING | TM_CONST;
   case V_EMPTY:
      return TM_EMPTY;
   case V_PORT_CONN:
      error_at(vlog_loc(v), "sorry, arguments associated by name are not "
               "supported here");
      return TM_ERROR;
   case V_NULL:
      return TM_CLASS | TM_CONST;
   default:
      CANNOT_HANDLE(v);
   }
}

static void vlog_check_tcheck_event(vlog_node_t v)
{
   assert(vlog_kind(v) == V_TCHECK_EVENT);

   vlog_node_t val = vlog_param(v, 0);
   vlog_node_t cond = (vlog_params(v) > 1) ? vlog_param(v, 1) : NULL;

   if (vlog_kind(val) == V_EVENT)
      val = vlog_value(val);

   while (vlog_kind(val) == V_BIT_SELECT || vlog_kind(val) == V_PART_SELECT)
      val = vlog_value(val);

   if (vlog_kind(val) != V_REF || !vlog_has_ref(val))
      return;   // Was an earlier error

   vlog_node_t ref = vlog_ref(val);
   vlog_kind_t ref_kind = vlog_kind(ref);

   switch (ref_kind) {
   case V_PORT_DECL:
   case V_VAR_DECL:
   case V_NET_DECL:
      break;
   default:
      {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(val));
         diag_printf(d, "invalid specify terminal descriptor kind: %s",
                     vlog_kind_str(ref_kind));
         diag_emit(d);
      }
   }

   if (cond != NULL)
      vlog_check_expr(cond);
}

static bool is_variable_port(vlog_node_t v)
{
   // True for a port such as "output reg x" which does not have a separate
   // declaration

   return vlog_kind(v) == V_PORT_DECL && !vlog_has_ref(v)
      && vlog_subkind(v) == V_PORT_OUTPUT
      && !is_implicit_data_type(vlog_type(v));
}

static void vlog_check_tcheck(vlog_node_t v)
{
   vlog_tcheck_kind_t kind = vlog_subkind(v);

   if (vlog_params(v) > 3) {
      vlog_node_t notifier = vlog_param(v, 3);
      if (vlog_kind(notifier) == V_REF && vlog_has_ref(notifier)
          && vlog_is_net(notifier)
          && !is_variable_port(vlog_ref(notifier)))
         error_at(vlog_loc(notifier), "notifier %pQ must be a variable",
                  vlog_ident(notifier));
   }

   switch (kind) {
   case V_TCHECK_SETUP:
   case V_TCHECK_HOLD:
   case V_TCHECK_WIDTH:
   case V_TCHECK_PERIOD:
   case V_TCHECK_SKEW:
   case V_TCHECK_RECOVERY:
   case V_TCHECK_REMOVAL:
      {
         vlog_check_tcheck_event(vlog_param(v, 0));
         vlog_check_tcheck_event(vlog_param(v, 1));

         vlog_node_t limit = vlog_param(v, 2);
         type_mask_t tmask = vlog_check_expr(limit);

         if ((tmask & TM_CONST) == 0) {
            diag_t *d = diag_new(DIAG_ERROR, vlog_loc(limit));
            diag_printf(d, "not a constant expression");
            diag_hint(d, vlog_loc(limit), "have '%s'", type_mask_str(tmask));
            diag_emit(d);
         }
      }
      break;

   default:
      break;
   }
}

static void vlog_check_specify(vlog_node_t v)
{
   const int n_stmts = vlog_stmts(v);

   for (int i = 0; i < n_stmts; i++) {
      vlog_node_t stmt = vlog_stmt(v, i);

      switch (vlog_kind(stmt)) {
      case V_TCHECK:
         vlog_check_tcheck(stmt);
         break;
      default:
         break;
      }
   }
}

void vlog_check(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_MODULE:
      if (vlog_has_type_params(v)) {
         // Checked again with the actual types during elaboration so leave
         // the original as it is
         v = vlog_copy(v, NULL, NULL);
      }
      vlog_check_module(v);
      break;
   case V_PACKAGE:
   case V_NAMESPACE:
      vlog_check_package(v);
      break;
   case V_CLASS_DECL:
      vlog_check_class_decl(v);
      break;
   case V_VIRTUAL_TYPE:
      break;
   case V_NET_DECL:
      vlog_check_net_decl(v);
      break;
   case V_VAR_DECL:
   case V_LOCAL_DECL:
      vlog_check_var_decl(v);
      break;
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
      vlog_check_port_decl(v);
      break;
   case V_PARAM_DECL:
      vlog_check_param_decl(v);
      break;
   case V_LOCALPARAM:
      vlog_check_localparam(v);
      break;
   case V_SPECPARAM:
      vlog_check_expr(vlog_value(v));
      break;
   case V_GENVAR_DECL:
      vlog_check_genvar_decl(v);
      break;
   case V_TYPE_DECL:
      vlog_check_type_decl(v);
      break;
   case V_ENUM_DECL:
      vlog_check_enum_decl(v);
      break;
   case V_STRUCT_DECL:
      vlog_check_struct_decl(v);
      break;
   case V_UNION_DECL:
      vlog_check_union_decl(v);
      break;
   case V_ENUM_NAME:
      vlog_check_enum_name(v);
      break;
   case V_ALWAYS:
      repeat_depth++;
      vlog_check_always(v);
      repeat_depth--;
      break;
   case V_FINAL:
      vlog_check_stmts(v);
      vlog_check_no_fork(v, "a final procedure");
      vlog_visit_only(v, vlog_final_cb, NULL, V_USER_TCALL);
      vlog_visit_only(v, vlog_final_cb, NULL, V_NBASSIGN);
      for (int i = 0; i < vlog_stmts(v); i++)
         vlog_check_no_timing(vlog_stmt(v, i), "final procedures", true);
      break;
   case V_INITIAL:
      vlog_check_stmts(v);
      break;
   case V_FOREVER:
      repeat_depth++;
      vlog_check_stmts(v);
      repeat_depth--;
      break;
   case V_PROGRAM:
      vlog_check_decls(v);
      vlog_check_stmts(v);
      break;
   case V_SEQ_BLOCK:
   case V_GEN_BLOCK:
   case V_CONSTRUCTOR:
      vlog_check_decls(v);
      vlog_check_stmts(v);
      break;
   case V_INST_LIST:
      vlog_check_inst_list(v);
      break;
   case V_MOD_INST:
      vlog_check_mod_inst(v);
      break;
   case V_PORT_CONN:
      vlog_check_port_conn(v);
      break;
   case V_PARAM_ASSIGN:
      vlog_check_param_assign(v);
      break;
   case V_FUNC_DECL:
      repeat_depth++;
      vlog_check_func_decl(v);
      repeat_depth--;
      break;
   case V_TASK_DECL:
      repeat_depth++;
      vlog_check_task_decl(v);
      repeat_depth--;
      break;
   case V_TIMING:
      vlog_check_timing(v);
      break;
   case V_IF:
      vlog_check_if(v);
      break;
   case V_IF_GENERATE:
      vlog_check_if_generate(v);
      break;
   case V_COND:
      vlog_check_cond(v);
      break;
   case V_CASE:
      vlog_check_case(v);
      break;
   case V_FOR_LOOP:
      repeat_depth++;
      vlog_check_for_loop(v);
      repeat_depth--;
      break;
   case V_FOR_GENERATE:
      vlog_check_for_loop(v);
      break;
   case V_REPEAT:
      repeat_depth++;
      vlog_check_repeat(v);
      repeat_depth--;
      break;
   case V_WHILE:
   case V_DO_WHILE:
      repeat_depth++;
      vlog_check_while(v);
      repeat_depth--;
      break;
   case V_FOREACH:
      repeat_depth++;
      vlog_check_foreach(v);
      repeat_depth--;
      break;
   case V_BASSIGN:
      vlog_check_bassign(v);
      break;
   case V_NBASSIGN:
      vlog_check_nbassign(v);
      break;
   case V_RETURN:
      vlog_check_return(v);
      break;
   case V_SYS_TCALL:
      vlog_check_sys_tcall(v);
      break;
   case V_USER_TCALL:
      vlog_check_user_tcall(v);
      break;
   case V_SUPER_CALL:
      vlog_check_super_call(v);
      break;
   case V_VOID_CALL:
      if (vlog_is_queue_method(vlog_value(v)))
         vlog_check_queue_method(vlog_value(v), true);
      else if (vlog_kind(vlog_value(v)) == V_ARRAY_METHOD)
         vlog_check_array_method(vlog_value(v), true);
      else
         vlog_check_expr(vlog_value(v));
      break;
   case V_EVENT_CONTROL:
      vlog_check_event_control(v);
      break;
   case V_DELAY_CONTROL:
      vlog_check_delay_control(v);
      break;
   case V_GATE_INST:
      vlog_check_gate_inst(v);
      break;
   case V_ASSIGN:
      vlog_check_assign(v);
      break;
   case V_FORCE:
      vlog_check_force(v);
      break;
   case V_RELEASE:
      vlog_check_release(v);
      break;
   case V_OP_ASSIGN:
      vlog_check_op_assign(v);
      break;
   case V_PREFIX:
   case V_POSTFIX:
      vlog_check_prefix_postfix(v);
      break;
   case V_DEASSIGN:
      vlog_check_deassign(v);
      break;
   case V_PRIMITIVE:
      vlog_check_primitive(v);
      break;
   case V_DATA_TYPE:
      vlog_check_data_type(v);
      break;
   case V_DIMENSION:
      vlog_check_dimension(v);
      break;
   case V_WAIT:
      vlog_check_wait(v);
      break;
   case V_FORK:
      vlog_check_fork(v);
      break;
   case V_EVENT_TRIGGER:
      vlog_check_event_trigger(v);
      break;
   case V_SPECIFY:
      vlog_check_specify(v);
      break;
   case V_MODPORT:
      vlog_check_modport(v);
      break;
   case V_DPI_CALL:
      vlog_check_dpi_call(v);
      break;
   case V_INTERFACE_PORT:
      vlog_check_ranges(v);
      break;
   case V_IMPORT_DECL:
   case V_EXPORT_DECL:
   case V_DISABLE:
   case V_BREAK:
   case V_CONTINUE:
   case V_ASSUME:
   case V_COVER:
   case V_BIND:
      break;
   case V_NESTED:
      vlog_check(vlog_ref(v));
      break;
   case V_ASSERT:
      vlog_check_assert(v);
      break;
   case V_DEFPARAM:
      vlog_check_defparam(v);
      break;
   case V_CHECK:
      vlog_check_concurrent(v);
      break;
   case V_SAMPLE:
      vlog_check_sample(v);
      break;
   default:
      CANNOT_HANDLE(v);
   }
}
