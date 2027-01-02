//
//  Copyright (C) 2024-2026 Nick Gasson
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
#include "hash.h"
#include "ident.h"
#include "object.h"
#include "vpi/vpi-model.h"
#include "vpi/vpi_user.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define HANDLE_SIZE 64   // Address of a dynamic array

static vlog_node_t make_shape_type(vlog_shape_t s, const loc_t *loc,
                                   bool queue);
static vlog_node_t type_dimension(vlog_node_t v, int nth, vlog_node_t *base);
static bool type_part_match(vlog_node_t dt, int skip, vlog_node_t type);
static bool is_unpacked_dim(vlog_node_t dim);
static bool is_twostate_expr(vlog_node_t v);

bool vlog_is_net(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
      return vlog_has_ref(v) ? vlog_is_net(vlog_ref(v)) : false;
   case V_PORT_DECL:
      return vlog_has_ref(v) ? vlog_is_net(vlog_ref(v)) : true;
   case V_NET_DECL:
      return true;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      return vlog_is_net(vlog_value(v));
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (!vlog_is_net(vlog_param(v, i)))
               return false;
         }
         return true;
      }
   default:
      return false;
   }
}

unsigned vlog_dimensions(vlog_node_t v)
{
   return vlog_ranges(vlog_type(v)) + vlog_ranges(v);
}

bool vlog_get_const(vlog_node_t v, int64_t *value)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
      {
         number_t n = vlog_number(v);
         if (number_is_defined(n)) {
            *value = number_integer(n);
            return true;
         }
         else
            return false;
      }
   case V_REF:
      return vlog_get_const(vlog_ref(v), value);
   case V_LOCALPARAM:
   case V_PARAM_DECL:
      return vlog_get_const(vlog_value(v), value);
   case V_ENUM_NAME:
      {
         if (!vlog_has_value(v) || !vlog_get_const(vlog_value(v), value))
            return false;

         // The value is converted to the base type
         const unsigned width = vlog_width(v);
         if (width > 0 && width < 64) {
            const uint64_t bits = (uint64_t)*value << (64 - width);
            if (vlog_is_signed(v))
               *value = (int64_t)bits >> (64 - width);
            else
               *value = bits >> (64 - width);
         }

         return true;
      }
   case V_CONCAT:
      if (vlog_params(v) == 1 && !vlog_has_value(v))
         return vlog_get_const(vlog_param(v, 0), value);
      else
         return false;
   case V_UNARY:
      if (vlog_subkind(v) == V_UNARY_NEG && vlog_get_const(vlog_value(v), value)
          && *value > INT_MIN && *value <= INT_MAX) {
         *value = -*value;
         return true;
      }
      else
         return false;
   default:
      return false;
   }
}

int64_t vlog_must_be_const(vlog_node_t v)
{
   int64_t value;
   if (vlog_get_const(v, &value))
      return value;

   fatal_at(vlog_loc(v), "expression is not constant");
}

bool vlog_is_const(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
      return true;
   case V_REF:
      return vlog_is_const(vlog_ref(v));
   case V_LOCALPARAM:
   case V_PARAM_DECL:
      return vlog_is_const(vlog_value(v));
   case V_CONCAT:
      if (vlog_params(v) == 1 && !vlog_has_value(v))
         return vlog_is_const(vlog_param(v, 0));
      return false;
   default:
      return false;
   }
}

bool vlog_is_fill(vlog_node_t v)
{
   // True for an unbased unsized literal such as '1
   return vlog_kind(v) == V_NUMBER && number_is_fill(vlog_number(v));
}

bool vlog_is_up(vlog_node_t v)
{
   assert(vlog_kind(v) == V_DIMENSION);

   int64_t left, right;
   vlog_bounds(v, &left, &right);

   return left < right;   // A range such as [3:3] is descending
}

static bool get_bound(vlog_node_t v, int64_t *value)
{
   if (!vlog_get_const(v, value))
      return false;

   // The bound W - 1 is -1 when W is an unsigned parameter with value zero
   if (*value > INT32_MAX && *value <= UINT32_MAX)
      *value -= INT64_C(1) << 32;

   return true;
}

bool vlog_bounds(vlog_node_t v, int64_t *left, int64_t *right)
{
   bool is_defined = true;
   is_defined &= get_bound(vlog_left(v), left);
   is_defined &= get_bound(vlog_right(v), right);
   return is_defined;
}

static unsigned mul_size(unsigned a, unsigned b)
{
   return MIN((uint64_t)a * b, VLOG_SIZE_MAX);
}

unsigned vlog_size(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_DATA_TYPE:
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      {
         unsigned size = 1;

         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++) {
            vlog_node_t r = vlog_range(v, i);
            if (vlog_is_dynamic_dim(r))   // Address of the array
               return vlog_kind(v) == V_DATA_TYPE
                  ? mul_size(size, HANDLE_SIZE) : size;

            size = mul_size(size, vlog_size(r));
         }

         if (vlog_kind(v) == V_DATA_TYPE && vlog_has_type(v))
            // Packed array of structures
            size = mul_size(size, vlog_size(vlog_type(v)));
         else if (vlog_kind(v) == V_DATA_TYPE && vlog_subkind(v) == DT_STRING)
            size = mul_size(size, 32);   // Number of an entry in the table
         else if (vlog_kind(v) == V_DATA_TYPE
                  && (vlog_subkind(v) == DT_SEMAPHORE
                      || vlog_subkind(v) == DT_MAILBOX
                      || vlog_subkind(v) == DT_PROCESS
                      || vlog_subkind(v) == DT_CHANDLE))
            size = mul_size(size, 64);   // Number of the object or a pointer
         else if (vlog_kind(v) == V_DATA_TYPE
                  && (vlog_subkind(v) == DT_REAL
                      || vlog_subkind(v) == DT_SHORTREAL))
            size = mul_size(size, 64);   // In an array or structure

         return size;
      }
   case V_FUNC_DECL:
      return 1;  // No unpacked dimensions
   case V_PART_SELECT:
      if (vlog_subkind(v) != V_RANGE_CONST) {
         int64_t width;
         if (vlog_get_const(vlog_right(v), &width))
            return width;
         else
            return 0;  // Undefined
      }
      // Fall-through
   case V_DIMENSION:
      {
         int64_t left, right;
         if (vlog_kind(v) == V_DIMENSION && vlog_is_dynamic_dim(v))
            return 0;   // Unknown
         else if (vlog_kind(v) == V_DIMENSION
                  && vlog_subkind(v) == V_DIM_SIZE) {
            // Not yet converted to a range by vlog_fold
            if (vlog_get_const(vlog_right(v), &right) && right > 0)
               return right;
            else
               return 0;   // Unknown
         }

         if (!vlog_bounds(v, &left, &right))
            return 0;  // Undefined

         if (left < right)
            return MIN(right - left + 1, VLOG_SIZE_MAX);
         else
            return MIN(left - right + 1, VLOG_SIZE_MAX);
      }
   case V_TYPE_DECL:
      if (vlog_has_dynamic_dims(v)) {
         const vlog_shape_t s = { v };
         return vlog_shape_width(s);
      }
      // Fall-through
   case V_ENUM_DECL:
      return vlog_size(vlog_type(v));
   case V_UNION_DECL:
      if (vlog_flags(v) & VLOG_F_PACKED) {
         unsigned width = 0;

         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++)
            width = MAX(width, vlog_size(vlog_type(vlog_decl(v, i))));

         return width;
      }
      else
         return 0;  // Undefined
   case V_STRUCT_DECL:
      {
         // An unpacked structure is stored in the same way
         uint64_t width = 0;

         const unsigned align =
            vlog_has_handles(v) || vlog_has_objects(v) ? HANDLE_SIZE : 1;

         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++)
            width += ALIGN_UP((uint64_t)vlog_size(vlog_type(vlog_decl(v, i))),
                              align);

         return MIN(width, VLOG_SIZE_MAX);
      }
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return HANDLE_SIZE;   // Address of the object
   default:
      CANNOT_HANDLE(v);
   }
}

unsigned vlog_total_elements(vlog_node_t decl)
{
   // The number of elements in the unpacked dimensions of a declaration

   switch (vlog_kind(decl)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      return vlog_size(decl);
   default:
      return 1;
   }
}

unsigned vlog_width(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
   case V_STRING:
      return number_width(vlog_number(v));
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return HANDLE_SIZE;
   case V_REAL:
   case V_NULL:
      return 0;  // Undefined
   case V_REF:
      {
         // The width of an unpacked array is that of all the elements
         vlog_node_t decl = vlog_ref(v);
         return vlog_width(decl) * vlog_total_elements(decl);
      }
   case V_MEMBER_REF:
      {
         // Only the member of a class can have unpacked dimensions here
         vlog_node_t decl = vlog_ref(v);
         return vlog_width(decl) * vlog_total_elements(decl);
      }
   case V_USER_FCALL:
      return vlog_width(vlog_ref(v));
   case V_PORT_DECL:
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_TF_PORT_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_FUNC_DECL:
   case V_GENVAR_DECL:
   case V_ENUM_NAME:
   case V_ENUM_DECL:
   case V_LOCAL_DECL:
      if (vlog_kind(v) != V_ENUM_DECL && vlog_has_dynamic_dims(v))
         return HANDLE_SIZE * MAX(1, vlog_size(vlog_type(v)) / HANDLE_SIZE);
      return vlog_size(vlog_type(v));   // Of one element of an array
   case V_HIER_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t decl = vlog_ref(v);
         return vlog_width(decl) * vlog_total_elements(decl);
      }
      else
         fatal_at(vlog_loc(v), "unbound hierarchical reference");
   case V_BIT_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         const vlog_shape_t s = vlog_shape_of(v);
         if (s.decl != NULL && vlog_has_dynamic_dims(s.decl))
            return vlog_shape_width(s);

         unsigned width = vlog_width(value);

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t dim = vlog_get_dim(value, i);
            if (dim == NULL)
               width = vlog_is_string_char(v) ? 8 : 1;
            else
               width /= MAX(1, vlog_size(dim));
         }

         return width;
      }
   case V_PART_SELECT:
      {
         // Each element of a packed array may have more than one bit
         vlog_node_t value = vlog_value(v);
         if (vlog_is_dynamic(v))
            return HANDLE_SIZE;

         const unsigned nelems = vlog_size(v);

         if (vlog_kind(value) == V_HIER_REF && !vlog_has_ref(value))
            return nelems;

         vlog_node_t dim = vlog_get_dim(value, 0);
         if (dim == NULL)
            return nelems;

         const unsigned dim_size = vlog_size(dim);
         if (dim_size == 0)
            return nelems;   // Not a constant

         return nelems * MAX(1, vlog_width(value) / dim_size);
      }
   case V_CONCAT:
      {
         unsigned width = 0;

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            width += vlog_width(vlog_param(v, i));

         if (vlog_has_value(v)) {
            int64_t repeat;
            if (vlog_get_const(vlog_value(v), &repeat))
               width *= MAX(0, repeat);
            else
               return 0;  // Undefined
         }

         return width;
      }
   case V_COND_EXPR:
      return MAX(vlog_width(vlog_left(v)), vlog_width(vlog_right(v)));
   case V_INSIDE:
      return 1;
   case V_PREFIX:
   case V_POSTFIX:
   case V_OP_ASSIGN:
      return vlog_width(vlog_target(v));
   case V_MIN_TYP_MAX:
   case V_SPECPARAM:
      return vlog_width(vlog_value(v));
   case V_UNARY:
      switch (vlog_subkind(v)) {
      case V_UNARY_BITNEG:
      case V_UNARY_IDENTITY:
      case V_UNARY_NEG:
         return vlog_width(vlog_value(v));
      case V_UNARY_NOT:
      case V_UNARY_AND:
      case V_UNARY_OR:
      case V_UNARY_NAND:
      case V_UNARY_NOR:
      case V_UNARY_XOR:
      case V_UNARY_XNOR:
         return 1;
      default:
         CANNOT_HANDLE(v);
      }
   case V_BINARY:
      switch (vlog_subkind(v)) {
      case V_BINARY_PLUS:
      case V_BINARY_MINUS:
      case V_BINARY_TIMES:
      case V_BINARY_DIVIDE:
      case V_BINARY_MOD:
      case V_BINARY_OR:
      case V_BINARY_AND:
      case V_BINARY_XOR:
      case V_BINARY_XNOR:
      case V_BINARY_NAND:
      case V_BINARY_NOR:
         return MAX(vlog_width(vlog_left(v)), vlog_width(vlog_right(v)));
      case V_BINARY_SHIFT_LL:
      case V_BINARY_SHIFT_RL:
      case V_BINARY_SHIFT_LA:
      case V_BINARY_SHIFT_RA:
      case V_BINARY_EXP:
         return vlog_width(vlog_left(v));
      case V_BINARY_LOG_OR:
      case V_BINARY_LOG_AND:
      case V_BINARY_LT:
      case V_BINARY_LEQ:
      case V_BINARY_GT:
      case V_BINARY_GEQ:
      case V_BINARY_LOG_EQ:
      case V_BINARY_LOG_NEQ:
      case V_BINARY_CASE_EQ:
      case V_BINARY_CASE_NEQ:
      case V_BINARY_WILD_EQ:
      case V_BINARY_WILD_NEQ:
         return 1;
      default:
         CANNOT_HANDLE(v);
      }
   case V_STREAM:
      {
         unsigned width = 0;
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            width += vlog_width(vlog_param(v, i));

         return width;
      }
   case V_PATTERN_EXPR:
      return vlog_size(vlog_type(v));
   case V_METHOD_CALL:
      switch (vlog_subkind(v)) {
      case V_METHOD_ENUM_NUM:
         return 32;
      case V_METHOD_EVENT_TRIGGERED:
         return 1;
      case V_METHOD_ENUM_NAME:
         return vlog_enum_name_width(vlog_get_type(vlog_value(v)));
      case V_METHOD_ENUM_FIRST:
      case V_METHOD_ENUM_LAST:
      case V_METHOD_ENUM_NEXT:
      case V_METHOD_ENUM_PREV:
         return vlog_size(vlog_get_type(v));
      case V_METHOD_STRING_GETC:
         return 8;
      case V_METHOD_STRING_ATOREAL:
         return 0;  // Undefined
      default:
         return 32;
      }
   case V_SYS_FCALL:
      switch (vlog_subkind(v)) {
      case V_SYSTF_UNSIGNED:
      case V_SYSTF_SIGNED:
         return vlog_width(vlog_param(v, 0));
      case V_SYSTF_ISUNKNOWN:
      case V_SYSTF_ONEHOT:
      case V_SYSTF_ONEHOT0:
         return 1;
      default:
         return vpi_func_size(vlog_ident(v));
      }
   case V_ARRAY_METHOD:
      if (vlog_has_type(v))
         return vlog_size(vlog_type(v));
      else
         return vlog_has_left(v) ? vlog_width(vlog_left(v)) : 0;
   case V_CAST:
      {
         if (vlog_has_type(v))
            return vlog_size(vlog_type(v));

         int64_t width;
         if (vlog_get_const(vlog_left(v), &width))
            return width;
         else
            return 0;  // Undefined
      }
   default:
      CANNOT_HANDLE(v);
   }
}

int64_t vlog_bits(vlog_node_t v)
{
   // Result of the $bits system function for a type, object, or expression
   // including any unpacked dimensions, or zero if this is not known, see
   // 1800-2023 section 20.6.2

   switch (vlog_kind(v)) {
   case V_DATA_TYPE:
      switch (vlog_subkind(v)) {
      case DT_REAL:
         return 64;
      case DT_SHORTREAL:
         return 32;
      case DT_STRING:
      case DT_EVENT:
      case DT_SEMAPHORE:
      case DT_MAILBOX:
      case DT_PROCESS:
      case DT_CHANDLE:
         return 0;
      default:
         return vlog_size(v);
      }
   case V_STRING:
      // The empty string is the same as 8'h00, see 1800-2023 section 11.10.3
      return MAX(8, vlog_width(v));
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return 0;
   case V_ENUM_DECL:
      return vlog_bits(vlog_type(v));
   case V_TYPE_DECL:
      {
         if (vlog_has_dynamic_dims(v))
            return 0;

         int64_t bits = vlog_bits(vlog_type(v));

         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++)
            bits *= vlog_size(vlog_range(v, i));

         return bits;
      }
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const bool is_union = vlog_kind(v) == V_UNION_DECL;
         int64_t bits = 0;

         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++) {
            const int64_t member = vlog_bits(vlog_decl(v, i));
            if (member == 0)
               return 0;

            bits = is_union ? MAX(bits, member) : bits + member;
         }

         return bits;
      }
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      {
         if (vlog_has_dynamic_dims(v))
            return 0;

         // The unpacked dimensions of the type were added to the object
         vlog_node_t dt = vlog_type(v);
         while (vlog_kind(dt) == V_TYPE_DECL)
            dt = vlog_type(dt);

         int64_t bits = vlog_bits(dt);

         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++)
            bits *= vlog_size(vlog_range(v, i));

         return bits;
      }
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
      return vlog_has_ref(v) ? vlog_bits(vlog_ref(v)) : 0;
   case V_BIT_SELECT:
      {
         const vlog_shape_t s = vlog_shape_of(v);
         if (s.decl != NULL && vlog_has_dynamic_dims(s.decl)) {
            vlog_node_t leaf = vlog_shape_leaf(s);
            return vlog_shape_dynamic(s) ? 0
               : (vlog_shape_unpacked(s) == 0 && vlog_is_element(v))
               ? vlog_bits(leaf) : vlog_shape_width(s);
         }

         vlog_node_t value = vlog_value(v);
         int64_t bits = vlog_bits(value);

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t dim = vlog_get_dim(value, i);
            const unsigned size = dim == NULL ? bits : vlog_size(dim);
            if (size == 0)
               return 0;

            bits /= size;
         }

         return bits;
      }
   default:
      return vlog_is_real(v) ? 64 : vlog_width(v);
   }
}

bool vlog_is_type_query(vlog_systf_t subk)
{
   // System functions whose argument may be a data type and is never
   // evaluated

   switch (subk) {
   case V_SYSTF_BITS:
   case V_SYSTF_SIZE:
   case V_SYSTF_LEFT:
   case V_SYSTF_RIGHT:
   case V_SYSTF_LOW:
   case V_SYSTF_HIGH:
   case V_SYSTF_INCREMENT:
   case V_SYSTF_DIMENSIONS:
   case V_SYSTF_UNPACKED_DIMENSIONS:
   case V_SYSTF_TYPE_MATCH:
   case V_SYSTF_TYPENAME:
      return true;
   default:
      return false;
   }
}

typedef struct {
   int     total;      // Number of dimensions
   int     unpacked;   // How many of these are unpacked
   int     nth;        // Find the bounds of this one, counted from zero
   int64_t leaf;       // Width of an element of the innermost dimension
   bool    found;
   int64_t left;
   int64_t right;
} query_dims_t;

static void query_range(vlog_node_t v, query_dims_t *q)
{
   if (q->total++ == q->nth) {
      // The bounds of a dynamic array are only known at runtime
      q->found = !vlog_is_dynamic_dim(v)
         && vlog_bounds(v, &(q->left), &(q->right));
   }
}

static void query_width(int64_t width, query_dims_t *q)
{
   // Like a vector [n-1:0]
   if (q->total++ == q->nth) {
      q->found = true;
      q->left  = width - 1;
      q->right = 0;
   }
}

static bool query_dims(vlog_node_t v, query_dims_t *q)
{
   // Count the dimensions of a type, object, or expression from the slowest
   // varying one and get the bounds of one of them, see 1800-2023 section
   // 20.7.  Returns false if the type is not supported.

   switch (vlog_kind(v)) {
   case V_DATA_TYPE:
      {
         switch (vlog_subkind(v)) {
         case DT_STRING:
            q->total++;   // The bounds depend on the value
            return true;
         case DT_EVENT:
         case DT_SEMAPHORE:
         case DT_MAILBOX:
         case DT_PROCESS:
         case DT_CHANDLE:
            return false;
         case DT_REAL:
         case DT_SHORTREAL:
         case DT_REALTIME:
            return true;
         default:
            break;
         }

         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++)
            query_range(vlog_range(v, i), q);

         if (vlog_has_type(v))
            return query_dims(vlog_type(v), q);
         else if (nranges == 0 && vlog_size(v) > 1)
            query_width(vlog_size(v), q);   // Predefined integer type

         q->leaf = 1;
         return true;
      }
   case V_ENUM_DECL:
      return query_dims(vlog_type(v), q);
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      if (vlog_flags(v) & VLOG_F_PACKED)
         query_width(vlog_size(v), q);
      else if (vlog_kind(v) == V_STRUCT_DECL)
         q->leaf = vlog_size(v);
      return true;
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return false;
   case V_TYPE_DECL:
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      {
         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++) {
            query_range(vlog_range(v, i), q);
            q->unpacked++;
         }

         // The unpacked dimensions of the type were added to the object
         vlog_node_t dt = vlog_type(v);
         if (!vlog_has_dynamic_dims(dt)) {
            while (vlog_kind(v) != V_TYPE_DECL && vlog_kind(dt) == V_TYPE_DECL)
               dt = vlog_type(dt);
         }

         return query_dims(dt, q);
      }
   case V_GENVAR_DECL:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_ENUM_NAME:
      return query_dims(vlog_type(v), q);
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
   case V_USER_FCALL:
      return vlog_has_ref(v) && query_dims(vlog_ref(v), q);
   case V_BIT_SELECT:
      {
         // Each index removes one dimension
         const int nparams = vlog_params(v);
         query_dims_t sub = { .nth = q->nth + nparams };
         if (!query_dims(vlog_value(v), &sub))
            return false;

         *q = sub;
         q->nth     -= nparams;
         q->total    = MAX(0, sub.total - nparams);
         q->unpacked = MAX(0, sub.unpacked - nparams);
         return true;
      }
   case V_ARRAY_METHOD:
      if (vlog_is_dynamic(v))
         return query_dims(vlog_type(v), q);
      // Fall-through
   default:
      if (vlog_is_real(v))
         return true;

      query_width(vlog_width(v), q);
      return true;
   }
}

bool vlog_type_query(vlog_node_t v, int64_t *result)
{
   if (vlog_subkind(v) == V_SYSTF_TYPE_MATCH) {
      *result = vlog_type_match(vlog_param(v, 0), vlog_param(v, 1));
      return true;
   }
   else if (vlog_subkind(v) == V_SYSTF_TYPENAME)
      return false;   // The result is a string

   // Result of a system function which depends only on the type of its
   // argument.  Returns false if it is not known: this includes the bounds
   // of a dimension which does not exist.

   const vlog_systf_t subk = vlog_subkind(v);
   vlog_node_t arg = vlog_param(v, 0);

   if (subk == V_SYSTF_BITS)
      return (*result = vlog_bits(arg)) > 0;
   else if (!is_data_type(arg) && vlog_kind(arg) != V_STRING
            && vlog_is_string(arg) && vlog_params(v) == 1) {
      // Like a dynamic array of characters except for the dimensions
      switch (subk) {
      case V_SYSTF_DIMENSIONS:          *result = 1; return true;
      case V_SYSTF_UNPACKED_DIMENSIONS: *result = 0; return true;
      case V_SYSTF_INCREMENT:           *result = -1; return true;
      case V_SYSTF_LEFT:
      case V_SYSTF_LOW:                 *result = 0; return true;
      default:                          return false;
      }
   }

   int64_t nth = 1;
   if (vlog_params(v) > 1 && !vlog_get_const(vlog_param(v, 1), &nth))
      return false;
   else if (nth < 1 || nth > INT_MAX)
      return false;

   query_dims_t q = { .nth = nth - 1 };
   if (!query_dims(arg, &q))
      return false;

   switch (subk) {
   case V_SYSTF_DIMENSIONS:
      *result = q.total;
      return true;
   case V_SYSTF_UNPACKED_DIMENSIONS:
      *result = q.unpacked;
      return true;
   default:
      break;
   }

   // The bounds of a scalar or structure which is not an element of an
   // array are those of a vector
   if (q.total == 0 && q.leaf > 0)
      query_width(q.leaf, &q);

   if (!q.found)
      return false;

   const int64_t low = MIN(q.left, q.right), high = MAX(q.left, q.right);

   switch (subk) {
   case V_SYSTF_SIZE:      *result = high - low + 1; break;
   case V_SYSTF_LEFT:      *result = q.left; break;
   case V_SYSTF_RIGHT:     *result = q.right; break;
   case V_SYSTF_LOW:       *result = low; break;
   case V_SYSTF_HIGH:      *result = high; break;
   case V_SYSTF_INCREMENT: *result = q.left >= q.right ? 1 : -1; break;
   default:
      should_not_reach_here();
   }

   return true;
}

static bool is_array_result(vlog_node_t v)
{
   // True for a dynamic array which is the result of a method or function

   switch (vlog_kind(v)) {
   case V_ARRAY_METHOD:
   case V_USER_FCALL:
      return vlog_is_dynamic(v);
   default:
      return false;
   }
}

bool vlog_is_signed(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
      return number_signed(vlog_number(v));
   case V_REAL:
      return true;
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_LOCAL_DECL:
   case V_GENVAR_DECL:
   case V_TYPE_DECL:
   case V_ENUM_DECL:
   case V_ENUM_NAME:
      return vlog_is_signed(vlog_type(v));
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
   case V_USER_FCALL:
      return vlog_has_ref(v) && vlog_is_signed(vlog_ref(v));
   case V_BIT_SELECT:
      if (vlog_is_element(v))
         return vlog_is_signed(vlog_value(v));
      else if (vlog_kind(vlog_value(v)) != V_ARRAY_METHOD
               && !is_array_result(vlog_value(v))
               && !vlog_has_ref(vlog_value(v)))
         return false;
      else {
         vlog_node_t d = vlog_get_dim(vlog_value(v), vlog_params(v) - 1);
         return d != NULL && !!(vlog_flags(d) & VLOG_F_SIGNED);
      }
   case V_PART_SELECT:
      return false;
   case V_UNARY:
      switch (vlog_subkind(v)) {
      case V_UNARY_BITNEG:
      case V_UNARY_IDENTITY:
      case V_UNARY_NEG:
         return vlog_is_signed(vlog_value(v));
      default:
         return false;   // Result is one bit unsigned
      }
   case V_BINARY:
      switch (vlog_subkind(v)) {
      case V_BINARY_LOG_OR:
      case V_BINARY_LOG_AND:
      case V_BINARY_LT:
      case V_BINARY_LEQ:
      case V_BINARY_GT:
      case V_BINARY_GEQ:
      case V_BINARY_LOG_EQ:
      case V_BINARY_LOG_NEQ:
      case V_BINARY_CASE_EQ:
      case V_BINARY_CASE_NEQ:
      case V_BINARY_WILD_EQ:
      case V_BINARY_WILD_NEQ:
         return false;   // Result is one bit unsigned
      case V_BINARY_SHIFT_LL:
      case V_BINARY_SHIFT_RL:
      case V_BINARY_SHIFT_LA:
      case V_BINARY_SHIFT_RA:
      case V_BINARY_EXP:
         return vlog_is_signed(vlog_left(v));
      default:
         return vlog_is_signed(vlog_left(v)) && vlog_is_signed(vlog_right(v));
      }
   case V_COND_EXPR:
      return vlog_is_signed(vlog_left(v)) && vlog_is_signed(vlog_right(v));
   case V_METHOD_CALL:
      switch (vlog_subkind(v)) {
      case V_METHOD_ENUM_NUM:
         return true;
      case V_METHOD_ENUM_FIRST:
      case V_METHOD_ENUM_LAST:
      case V_METHOD_ENUM_NEXT:
      case V_METHOD_ENUM_PREV:
         return vlog_is_signed(vlog_get_type(v));
      case V_METHOD_STRING_LEN:
      case V_METHOD_STRING_GETC:
      case V_METHOD_STRING_COMPARE:
      case V_METHOD_STRING_ICOMPARE:
      case V_METHOD_STRING_ATOI:
      case V_METHOD_STRING_ATOHEX:
      case V_METHOD_STRING_ATOOCT:
      case V_METHOD_STRING_ATOBIN:
      case V_METHOD_STRING_ATOREAL:
      case V_METHOD_QUEUE_TRY_GET:
      case V_METHOD_QUEUE_TRY_PEEK:
      case V_METHOD_QUEUE_TRY_PUT:
      case V_METHOD_QUEUE_NUM:
      case V_METHOD_KEY_TRY_GET:
      case V_METHOD_PROCESS_STATUS:
         return true;
      default:
         return false;
      }
   case V_SYS_FCALL:
      switch (vlog_subkind(v)) {
      case V_SYSTF_SIGNED:    return true;
      case V_SYSTF_UNSIGNED:  return false;
      case V_SYSTF_ISUNKNOWN: return false;
      case V_SYSTF_ONEHOT:    return false;
      case V_SYSTF_ONEHOT0:   return false;
      default:
         {
            // Integer and real functions are signed but time is not
            const PLI_INT32 type = vpi_func_type(vlog_ident(v));
            return type != vpiTimeFunc && type != vpiSizedFunc;
         }
      }
   case V_PREFIX:
   case V_POSTFIX:
   case V_OP_ASSIGN:
      return vlog_is_signed(vlog_target(v));
   case V_ARRAY_METHOD:
      return vlog_has_type(v) ? vlog_is_signed(vlog_type(v))
         : vlog_has_left(v) && vlog_is_signed(vlog_left(v));
   case V_CAST:
      if (vlog_has_type(v))
         return vlog_is_signed(vlog_type(v));
      // Fall-through
   case V_MIN_TYP_MAX:
      return vlog_is_signed(vlog_value(v));
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      return !!(vlog_flags(v) & VLOG_F_SIGNED);
   case V_DATA_TYPE:
      switch (vlog_subkind(v)) {
      case DT_REAL:
      case DT_REALTIME:
      case DT_SHORTREAL:
         return true;   // Operand is converted to real as a signed value
      default:
         return !!(vlog_flags(v) & VLOG_F_SIGNED);
      }
   default:
      return false;
   }
}

bool vlog_is_real(vlog_node_t v)
{
   // True if the expression or declaration has a real type

   switch (vlog_kind(v)) {
   case V_REAL:
      return true;
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_LOCAL_DECL:
   case V_TYPE_DECL:
      return vlog_has_type(v) && vlog_is_real(vlog_type(v));
   case V_DATA_TYPE:
      switch (vlog_subkind(v)) {
      case DT_REAL:
      case DT_REALTIME:
      case DT_SHORTREAL:
         return true;
      default:
         return false;
      }
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
   case V_USER_FCALL:
      return vlog_has_ref(v) && vlog_is_real(vlog_ref(v));
   case V_CAST:
      return vlog_subkind(v) == V_CAST_TYPE && vlog_is_real(vlog_type(v));
   case V_ARRAY_METHOD:
      return vlog_has_type(v) ? vlog_is_real(vlog_type(v))
         : vlog_has_left(v) && vlog_is_real(vlog_left(v));
   case V_METHOD_CALL:
      return vlog_subkind(v) == V_METHOD_STRING_ATOREAL;
   case V_PREFIX:
   case V_POSTFIX:
   case V_OP_ASSIGN:
      return vlog_is_real(vlog_target(v));
   case V_BIT_SELECT:
   case V_MIN_TYP_MAX:
   case V_SPECPARAM:
      return vlog_is_real(vlog_value(v));
   case V_UNARY:
      switch (vlog_subkind(v)) {
      case V_UNARY_IDENTITY:
      case V_UNARY_NEG:
         return vlog_is_real(vlog_value(v));
      default:
         return false;
      }
   case V_BINARY:
      switch (vlog_subkind(v)) {
      case V_BINARY_PLUS:
      case V_BINARY_MINUS:
      case V_BINARY_TIMES:
      case V_BINARY_DIVIDE:
      case V_BINARY_EXP:
         return vlog_is_real(vlog_left(v)) || vlog_is_real(vlog_right(v));
      default:
         return false;
      }
   case V_COND_EXPR:
      return vlog_is_real(vlog_left(v)) || vlog_is_real(vlog_right(v));
   case V_SYS_FCALL:
      switch (vlog_subkind(v)) {
      case V_SYSTF_SIGNED:
      case V_SYSTF_UNSIGNED:
      case V_SYSTF_BITS:
      case V_SYSTF_ISUNKNOWN:
         return false;
      default:
         return vpi_func_type(vlog_ident(v)) == vpiRealFunc;
      }
   default:
      return false;
   }
}

static int all_unpacked_dims(vlog_node_t v)
{
   const vlog_shape_t s = vlog_shape_of(v);
   if (s.decl != NULL && vlog_has_dynamic_dims(s.decl))
      return vlog_shape_unpacked(s);
   else
      return vlog_unpacked_dims(v);
}

static bool has_string_elements(vlog_node_t v)
{
   // True for an object of string type or an array of these

   if (!vlog_has_ref(v))
      return false;

   vlog_node_t decl = vlog_ref(v);
   switch (vlog_kind(decl)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_FUNC_DECL:
      break;
   default:
      return false;
   }

   vlog_node_t dt = vlog_has_type(decl) ? vlog_type(decl) : NULL;
   while (dt != NULL && vlog_kind(dt) == V_TYPE_DECL)
      dt = vlog_has_type(dt) ? vlog_type(dt) : NULL;

   while (dt != NULL && vlog_kind(dt) == V_DATA_TYPE && vlog_has_type(dt)) {
      dt = vlog_type(dt);
      while (vlog_kind(dt) == V_TYPE_DECL && vlog_has_type(dt))
         dt = vlog_type(dt);
   }

   return dt != NULL && vlog_kind(dt) == V_DATA_TYPE
      && vlog_subkind(dt) == DT_STRING;
}

bool vlog_is_literal_concat(vlog_node_t v)
{
   // True for a concatenation of string literals

   if (vlog_kind(v) != V_CONCAT)
      return false;

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) != V_STRING && !vlog_is_literal_concat(p))
         return false;
   }

   return nparams > 0;
}

bool vlog_is_string(vlog_node_t v)
{
   // True if the expression, declaration, or type has the string type which
   // is not the case for a string literal

   switch (vlog_kind(v)) {
   case V_DATA_TYPE:
      return vlog_subkind(v) == DT_STRING && vlog_ranges(v) == 0;
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_TYPE_DECL:
      if (vlog_ranges(v) > 0)
         return false;
      // Fall-through
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
      return vlog_has_type(v) && vlog_is_string(vlog_type(v));
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
   case V_USER_FCALL:
      return vlog_has_ref(v) && vlog_is_string(vlog_ref(v));
   case V_BIT_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         switch (vlog_kind(value)) {
         case V_REF:
         case V_MEMBER_REF:
         case V_HIER_REF:
            return has_string_elements(value)
               && vlog_params(v) == all_unpacked_dims(value);
         default:
            return is_array_result(value) && vlog_is_element(v)
               && vlog_is_string(vlog_shape_leaf(vlog_shape_of(v)));
         }
      }
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (vlog_is_string(vlog_param(v, i)))
               return true;
         }

         return false;
      }
   case V_COND_EXPR:
      return vlog_is_string(vlog_left(v)) || vlog_is_string(vlog_right(v));
   case V_OP_ASSIGN:
      return vlog_is_string(vlog_target(v));
   case V_MIN_TYP_MAX:
      return vlog_is_string(vlog_value(v));
   case V_CAST:
      return vlog_subkind(v) == V_CAST_PATTERN
         || (vlog_subkind(v) == V_CAST_TYPE && vlog_is_string(vlog_type(v)));
   case V_ARRAY_METHOD:
      return vlog_has_type(v) && vlog_is_string(vlog_type(v));
   case V_SYS_FCALL:
      return icmp(vlog_ident(v), "$sformatf")
         || vlog_subkind(v) == V_SYSTF_TYPENAME;
   case V_METHOD_CALL:
      switch (vlog_subkind(v)) {
      case V_METHOD_ENUM_NAME:
      case V_METHOD_STRING_TOUPPER:
      case V_METHOD_STRING_TOLOWER:
      case V_METHOD_STRING_SUBSTR:
         return true;
      default:
         return vlog_is_string_update(v);
      }
   default:
      return false;
   }
}

bool vlog_is_string_char(vlog_node_t v)
{
   // True if an index selects one character of a string

   if (vlog_kind(v) != V_BIT_SELECT)
      return false;

   vlog_node_t value = vlog_value(v);
   switch (vlog_kind(value)) {
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
      return has_string_elements(value)
         && vlog_params(v) == all_unpacked_dims(value) + 1;
   default:
      {
         if (!is_array_result(value))
            return false;

         const vlog_shape_t s = vlog_shape_of(value);
         return vlog_params(v) == vlog_shape_unpacked(s) + 1
            && vlog_is_string(vlog_shape_leaf(s));
      }
   }
}

bool vlog_is_string_update(vlog_node_t v)
{
   // True for the call of a method which changes a string: this gives the
   // new value

   if (vlog_kind(v) != V_METHOD_CALL)
      return false;

   switch (vlog_subkind(v)) {
   case V_METHOD_STRING_PUTC:
   case V_METHOD_STRING_ITOA:
   case V_METHOD_STRING_HEXTOA:
   case V_METHOD_STRING_OCTTOA:
   case V_METHOD_STRING_BINTOA:
   case V_METHOD_STRING_REALTOA:
      return true;
   default:
      return false;
   }
}

bool vlog_is_element(vlog_node_t v)
{
   // True for a select which gives a whole element of an unpacked array:
   // the result has the type of the element, unlike a bit or part select
   // of a vector which is always unsigned

   assert(vlog_kind(v) == V_BIT_SELECT);

   vlog_node_t value = vlog_value(v);
   if (is_array_result(value))
      return vlog_shape_unpacked(vlog_shape_of(value)) == vlog_params(v);
   else if (vlog_kind(value) == V_ARRAY_METHOD || !vlog_has_ref(value))
      return false;

   vlog_node_t decl = vlog_ref(value);
   switch (vlog_kind(decl)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      if (vlog_has_dynamic_dims(decl))
         return all_unpacked_dims(value) == vlog_params(v);
      else if (vlog_kind(decl) == V_TF_PORT_DECL)
         return false;
      return vlog_ranges(decl) == vlog_params(v);
   default:
      return false;
   }
}

static bool is_unpacked_dim(vlog_node_t dim)
{
   switch (vlog_subkind(dim)) {
   case V_DIM_UNPACKED:
   case V_DIM_SIZE:
   case V_DIM_UNSIZED:
   case V_DIM_QUEUE:
   case V_DIM_ASSOC:
      return true;
   default:
      return false;
   }
}

static int type_unpacked_dims(vlog_node_t dt)
{
   // Unpacked dimensions which are part of an array type made by
   // vlog_array_type

   int count = 0;
   if (dt != NULL && vlog_kind(dt) == V_DATA_TYPE) {
      const int nranges = vlog_ranges(dt);
      while (count < nranges && is_unpacked_dim(vlog_range(dt, count)))
         count++;
   }

   return count;
}

int vlog_unpacked_dims(vlog_node_t v)
{
   // The number of unpacked dimensions of the value of an expression or
   // object with the given type.  This is zero for a dynamic array or
   // queue which does not have a fixed size.

   const vlog_shape_t s = vlog_shape_of(v);
   if (s.decl != NULL && vlog_has_dynamic_dims(s.decl))
      return vlog_shape_dynamic(s) ? 0 : vlog_shape_unpacked(s);

   switch (vlog_kind(v)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      if (vlog_ranges(v) > 0)
         return vlog_ranges(v);
      // Fall-through
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_PATTERN_EXPR:
      return vlog_has_type(v) ? type_unpacked_dims(vlog_type(v)) : 0;
   case V_DATA_TYPE:
      return type_unpacked_dims(v);
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_USER_FCALL:
      return vlog_has_ref(v) ? vlog_unpacked_dims(vlog_ref(v)) : 0;
   case V_BIT_SELECT:
      return MAX(0, vlog_unpacked_dims(vlog_value(v)) - vlog_params(v));
   case V_PART_SELECT:
      return vlog_unpacked_dims(vlog_value(v));
   case V_OP_ASSIGN:
      return vlog_unpacked_dims(vlog_target(v));
   case V_COND_EXPR:
      return MAX(vlog_unpacked_dims(vlog_left(v)),
                 vlog_unpacked_dims(vlog_right(v)));
   default:
      return 0;
   }
}

bool vlog_is_ref_port(vlog_node_t v)
{
   // True for a subroutine argument which is passed by reference

   if (vlog_kind(v) != V_TF_PORT_DECL)
      return false;

   switch (vlog_subkind(v)) {
   case V_PORT_REF:
   case V_PORT_CONST_REF:
      return true;
   default:
      return false;
   }
}

bool vlog_is_array(vlog_node_t v)
{
   // True for an expression whose value is an unpacked array, such as the
   // name of one or a slice

   return vlog_unpacked_dims(v) > 0;
}

int vlog_max_selects(vlog_node_t v)
{
   // The number of index expressions that can follow a reference

   vlog_node_t decl = vlog_ref(v);
   int nunpacked = 0;
   switch (vlog_kind(decl)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      nunpacked = vlog_ranges(decl);
      break;
   default:
      break;
   }

   if (vlog_has_dynamic_dims(decl)) {
      const vlog_shape_t s = { decl };
      nunpacked = vlog_shape_unpacked(s);
   }

   vlog_node_t dt = vlog_type(decl);
   while (vlog_kind(dt) == V_TYPE_DECL || vlog_kind(dt) == V_ENUM_DECL)
      dt = vlog_type(dt);

   if (vlog_kind(dt) == V_STRUCT_DECL && !(vlog_flags(dt) & VLOG_F_PACKED))
      return nunpacked;
   else if (vlog_kind(dt) != V_DATA_TYPE)
      return nunpacked + 1;   // Packed structure
   else if (vlog_subkind(dt) == DT_STRING && !vlog_has_type(dt))
      return nunpacked + vlog_ranges(dt) + 1;   // One character
   else
      return nunpacked + vlog_ranges(dt) + vlog_has_type(dt);
}

bool vlog_is_dynamic_dim(vlog_node_t dim)
{
   // True for the dimension of a dynamic array, queue or associative array

   switch (vlog_subkind(dim)) {
   case V_DIM_UNSIZED:
   case V_DIM_QUEUE:
   case V_DIM_ASSOC:
      return true;
   default:
      return false;
   }
}

bool vlog_is_assoc_dim(vlog_node_t dim)
{
   return vlog_kind(dim) == V_DIMENSION && vlog_subkind(dim) == V_DIM_ASSOC;
}

bool vlog_is_key_type(vlog_node_t type)
{
   // True if the index of an associative array can have this type

   if (is_dependent_type(type))
      return true;   // Checked when the type is known
   else if (vlog_has_unpacked_dims(type) || vlog_has_handles(type))
      return false;

   type = vlog_get_type(type);

   switch (vlog_kind(type)) {
   case V_ENUM_DECL:
      return true;
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      return !!(vlog_flags(type) & VLOG_F_PACKED);
   case V_DATA_TYPE:
      switch (vlog_subkind(type)) {
      case DT_LOGIC:
      case DT_IMPLICIT:
      case DT_INTEGER:
      case DT_TIME:
      case DT_BIT:
      case DT_BYTE:
      case DT_SHORTINT:
      case DT_INT:
      case DT_LONGINT:
         return !vlog_is_array(type);
      case DT_STRING:
         return vlog_ranges(type) == 0;
      default:
         return false;
      }
   default:
      return false;
   }
}

vlog_node_t vlog_dynamic_default(vlog_node_t v)
{
   // The value of all the elements in new[n]('{ default : value })

   if (!vlog_has_value(v))
      return NULL;

   vlog_node_t p = vlog_value(v);
   if (vlog_kind(p) != V_PATTERN_EXPR || vlog_params(p) != 1
       || vlog_has_value(p) || vlog_has_left(vlog_param(p, 0)))
      return NULL;

   return vlog_right(vlog_param(p, 0));
}

vlog_node_t vlog_assoc_dim(vlog_node_t v)
{
   // Dimension of an expression or object which is an associative array or
   // NULL if it is not

   const vlog_shape_t s = vlog_shape_of(v);
   if (s.slice || !vlog_shape_dynamic(s))
      return NULL;

   vlog_node_t dim = vlog_shape_dim(s, 0);
   return vlog_is_assoc_dim(dim) ? dim : NULL;
}

bool vlog_same_keys(vlog_node_t a, vlog_node_t b)
{
   // True if the dimensions of two associative arrays have the same type

   if (!vlog_has_type(a) || !vlog_has_type(b))
      return !vlog_has_type(a) && !vlog_has_type(b);

   vlog_node_t atype = vlog_type(a), btype = vlog_type(b);
   return is_dependent_type(atype) || is_dependent_type(btype)
      || vlog_type_match(atype, btype);
}

bool vlog_has_assoc_select(vlog_node_t v)
{
   // True if the object is part of an element of an associative array

   for (;;) {
      switch (vlog_kind(v)) {
      case V_BIT_SELECT:
         {
            const vlog_shape_t s = vlog_shape_of(vlog_value(v));
            if (s.decl != NULL && vlog_has_dynamic_dims(s.decl)) {
               const int nparams = vlog_params(v);
               for (int i = 0; i < nparams; i++) {
                  vlog_node_t dim = vlog_shape_dim(s, i);
                  if (dim != NULL && vlog_is_assoc_dim(dim))
                     return true;
               }
            }
         }
         // Fall-through
      case V_PART_SELECT:
      case V_MEMBER_REF:
         v = vlog_value(v);
         break;
      default:
         return false;
      }
   }
}

bool vlog_is_array_update(vlog_node_t v)
{
   // True for a method which changes the array

   assert(vlog_kind(v) == V_ARRAY_METHOD);

   switch (vlog_subkind(v)) {
   case V_METHOD_ARRAY_PUSH_BACK:
   case V_METHOD_ARRAY_PUSH_FRONT:
   case V_METHOD_ARRAY_POP_BACK:
   case V_METHOD_ARRAY_POP_FRONT:
   case V_METHOD_ARRAY_INSERT:
   case V_METHOD_ARRAY_REMOVE:
   case V_METHOD_ARRAY_DELETE:
   case V_METHOD_ASSOC_DELETE:
   case V_METHOD_ARRAY_REVERSE:
   case V_METHOD_ARRAY_SORT:
   case V_METHOD_ARRAY_RSORT:
   case V_METHOD_ARRAY_SHUFFLE:
      return true;
   default:
      return false;
   }
}

bool vlog_has_dynamic_dims(vlog_node_t v)
{
   // True for the declaration of an object or a data type which is a
   // dynamic array or a fixed size array of these.  The members of a
   // structure are not included.

   for (; v != NULL; v = vlog_has_type(v) ? vlog_type(v) : NULL) {
      switch (vlog_kind(v)) {
      case V_VAR_DECL:
      case V_LOCAL_DECL:
      case V_TYPE_DECL:
      case V_DATA_TYPE:
         {
            const int nranges = vlog_ranges(v);
            for (int i = 0; i < nranges; i++) {
               if (vlog_is_dynamic_dim(vlog_range(v, i)))
                  return true;
            }

            if (vlog_kind(v) == V_DATA_TYPE && nranges > 0
                && !is_unpacked_dim(vlog_range(v, nranges - 1)))
               return false;   // Elements are packed
         }
         break;
      case V_TF_PORT_DECL:
      case V_FUNC_DECL:
      case V_DYNAMIC_NEW:
         break;
      default:
         return false;
      }
   }

   return false;
}

bool vlog_has_handles(vlog_node_t v)
{
   // True if the value contains the address of a dynamic array

   if (vlog_has_dynamic_dims(v))
      return true;

   for (;;) {
      switch (vlog_kind(v)) {
      case V_VAR_DECL:
      case V_LOCAL_DECL:
      case V_TYPE_DECL:
      case V_TF_PORT_DECL:
      case V_FUNC_DECL:
      case V_DATA_TYPE:
         if (!vlog_has_type(v))
            return false;
         v = vlog_type(v);
         break;
      case V_STRUCT_DECL:
         {
            if (vlog_flags(v) & VLOG_F_PACKED)
               return false;

            const int ndecls = vlog_decls(v);
            for (int i = 0; i < ndecls; i++) {
               if (vlog_has_handles(vlog_decl(v, i)))
                  return true;
            }
         }
         return false;
      default:
         return false;
      }
   }
}

bool vlog_is_handle_object(vlog_node_t v)
{
   // True for the declaration of a variable which contains dynamic arrays
   // or objects of a class and is never stored in a signal

   switch (vlog_kind(v)) {
   case V_VAR_DECL:
   case V_LOCAL_DECL:
      return vlog_has_handles(v) || vlog_has_objects(v);
   default:
      return false;
   }
}

bool vlog_has_objects(vlog_node_t v)
{
   // True if the value contains the address of an object of a class

   for (;;) {
      switch (vlog_kind(v)) {
      case V_VAR_DECL:
      case V_LOCAL_DECL:
      case V_TYPE_DECL:
      case V_TF_PORT_DECL:
      case V_FUNC_DECL:
      case V_DATA_TYPE:
         if (!vlog_has_type(v))
            return false;
         v = vlog_type(v);
         break;
      case V_CLASS_DECL:
      case V_VIRTUAL_TYPE:
         return true;
      case V_STRUCT_DECL:
         {
            if (vlog_flags(v) & VLOG_F_PACKED)
               return false;

            const int ndecls = vlog_decls(v);
            for (int i = 0; i < ndecls; i++) {
               if (vlog_has_objects(vlog_decl(v, i)))
                  return true;
            }
         }
         return false;
      default:
         return false;
      }
   }
}

unsigned vlog_member_offset(vlog_node_t type, vlog_node_t member)
{
   // Position of a member counted from the leftmost bit of a structure.
   // The addresses of dynamic arrays are always aligned in memory for the
   // garbage collector.

   if (vlog_kind(type) == V_UNION_DECL)
      return 0;

   const unsigned align =
      vlog_has_handles(type) || vlog_has_objects(type) ? HANDLE_SIZE : 1;
   unsigned offset = 0;

   const int ndecls = vlog_decls(type);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(type, i);
      const unsigned size = vlog_size(vlog_type(d));
      const unsigned slot = ALIGN_UP(size, align);

      if (d == member)
         return offset + slot - size;

      offset += slot;
   }

   should_not_reach_here();
}

vlog_shape_t vlog_shape_of(vlog_node_t v)
{
   vlog_shape_t s = {};

   switch (vlog_kind(v)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_TYPE_DECL:
   case V_DATA_TYPE:
      s.decl = v;
      break;
   case V_ENUM_NAME:
      s.decl = vlog_type(v);
      break;
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_USER_FCALL:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         if (vlog_kind(d) == V_PORT_DECL && vlog_has_ref(d))
            d = vlog_ref(d);
         return vlog_shape_of(d);
      }
      break;
   case V_BIT_SELECT:
      s = vlog_shape_of(vlog_value(v));
      s.skip += vlog_params(v);
      s.slice = false;
      break;
   case V_PART_SELECT:
      s = vlog_shape_of(vlog_value(v));
      if (s.decl != NULL && vlog_has_dynamic_dims(s.decl)) {
         vlog_node_t dim = vlog_shape_dim(s, 0);
         if (dim != NULL && is_unpacked_dim(dim))
            s.slice = true;
         else
            s.decl = NULL;
      }
      else
         s.decl = NULL;
      break;
   case V_DYNAMIC_NEW:
   case V_PATTERN_EXPR:
   case V_ARRAY_METHOD:
      if (vlog_has_type(v))
         return vlog_shape_of(vlog_type(v));
      break;
   case V_CAST:
      if (vlog_subkind(v) == V_CAST_TYPE)
         return vlog_shape_of(vlog_type(v));
      break;
   case V_COND_EXPR:
      s = vlog_shape_of(vlog_left(v));
      if (s.decl == NULL || !vlog_shape_dynamic(s))
         s = vlog_shape_of(vlog_right(v));
      if (s.decl != NULL && !vlog_shape_dynamic(s))
         s.decl = NULL;
      break;
   case V_OP_ASSIGN:
      return vlog_shape_of(vlog_target(v));
   default:
      break;
   }

   return s;
}

vlog_shape_t vlog_shape_elem(vlog_shape_t s)
{
   s.skip++;
   s.slice = false;
   return s;
}

static vlog_node_t shape_iter(vlog_shape_t s, int nth, vlog_node_t *base)
{
   nth += s.skip;

   vlog_node_t r = type_dimension(s.decl, nth, base);
   if (r != NULL)
      return r;

   while (*base != NULL && vlog_kind(*base) == V_ENUM_DECL) {
      // Continue with the dimensions of the base type
      vlog_node_t tmp;
      for (int i = 0; type_dimension(s.decl, i, &tmp) != NULL; i++)
         nth--;

      s.decl = vlog_type(*base);
      if ((r = type_dimension(s.decl, nth, base)) != NULL)
         return r;
   }

   return NULL;
}

vlog_node_t vlog_shape_dim(vlog_shape_t s, int nth)
{
   // Like vlog_get_dim

   vlog_node_t base = NULL;
   return shape_iter(s, nth, &base);
}

int vlog_shape_unpacked(vlog_shape_t s)
{
   int count = 0;
   for (vlog_node_t r; (r = vlog_shape_dim(s, count)) != NULL; count++) {
      if (!is_unpacked_dim(r))
         break;
   }

   return count;
}

bool vlog_shape_dynamic(vlog_shape_t s)
{
   // True if the value is a dynamic array or queue

   if (s.decl == NULL || !vlog_has_dynamic_dims(s.decl))
      return false;
   else if (s.slice)
      return true;

   vlog_node_t dim = vlog_shape_dim(s, 0);
   return dim != NULL && vlog_is_dynamic_dim(dim);
}

vlog_node_t vlog_shape_leaf(vlog_shape_t s)
{
   // Type of the elements after all the unpacked dimensions of an object
   // which has a dynamic dimension

   vlog_node_t type = s.decl;
   for (;;) {
      switch (vlog_kind(type)) {
      case V_VAR_DECL:
      case V_NET_DECL:
      case V_LOCAL_DECL:
      case V_TF_PORT_DECL:
      case V_FUNC_DECL:
      case V_PARAM_DECL:
      case V_LOCALPARAM:
         type = vlog_type(type);
         break;
      case V_TYPE_DECL:
         if (!vlog_has_unpacked_dims(type))
            return type;
         type = vlog_type(type);
         break;
      default:
         return type;
      }
   }
}

unsigned vlog_shape_width(vlog_shape_t s)
{
   // Number of bits in memory

   unsigned width = 1;
   vlog_node_t base = NULL, r;
   for (int i = 0; (r = shape_iter(s, i, &base)) != NULL; i++) {
      if (vlog_is_dynamic_dim(r))
         return mul_size(width, HANDLE_SIZE);

      width = mul_size(width, vlog_size(r));
   }

   vlog_node_t tmp;
   int total = 0;
   for (vlog_shape_t t = { s.decl }; shape_iter(t, total, &tmp); total++);

   const bool part = s.skip > total;   // Bit or character

   if (base == NULL)
      return width;

   switch (vlog_kind(base)) {
   case V_DATA_TYPE:
      if (vlog_subkind(base) == DT_STRING)
         return part ? 8 : mul_size(width, 32);
      else if (vlog_is_queue(base) || vlog_is_chandle(base))
         return mul_size(width, 64);
      else
         return width;
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      return part ? 1 : mul_size(width, vlog_size(base));
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return mul_size(width, HANDLE_SIZE);
   default:
      return 0;
   }
}

bool vlog_is_dynamic(vlog_node_t v)
{
   // True if the value of the expression or the object is a dynamic array
   // or a queue

   return vlog_shape_dynamic(vlog_shape_of(v));
}

bool is_top_level(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_MODULE:
   case V_PRIMITIVE:
   case V_INST_BODY:
   case V_PACKAGE:
   case V_PROGRAM:
   case V_NAMESPACE:
      return true;
   default:
      return false;
   }
}

bool is_data_type(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_DATA_TYPE:
   case V_ENUM_DECL:
   case V_STRUCT_DECL:
   case V_UNION_DECL:
   case V_TYPE_DECL:
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return true;
   default:
      return false;
   }
}

bool vlog_is_unresolved_name(vlog_node_t v)
{
   // Part of an object in another instance which is found during
   // elaboration

   switch (vlog_kind(v)) {
   case V_HIER_REF:
      return !vlog_has_ref(v);
   case V_BIT_SELECT:
   case V_MEMBER_REF:
      return vlog_is_unresolved_name(vlog_value(v));
   default:
      return false;
   }
}

bool is_dependent_type(vlog_node_t v)
{
   // True if the type is a type parameter without a value yet or a packed
   // array of one

   while (v != NULL) {
      switch (vlog_kind(v)) {
      case V_TYPE_DECL:
      case V_DATA_TYPE:
         if (vlog_flags(v) & VLOG_F_TYPE_PARAM)
            return true;
         else if (vlog_kind(v) == V_DATA_TYPE && vlog_has_value(v)) {
            v = vlog_value(v);   // Messages of a mailbox
            break;
         }
         else if (!vlog_has_type(v))
            return false;

         v = vlog_type(v);
         break;
      default:
         return false;
      }
   }

   return false;
}

bool vlog_has_type_params(vlog_node_t v)
{
   if (vlog_kind(v) != V_MODULE)
      return false;

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (vlog_kind(d) == V_TYPE_DECL && (vlog_flags(d) & VLOG_F_TYPE_PARAM))
         return true;
   }

   return false;
}

bool vlog_is_interface_type(vlog_node_t v)
{
   // A type taken from an interface which is not known yet.  This is like a
   // type parameter with a value found during elaboration.
   return vlog_kind(v) == V_TYPE_DECL && (vlog_flags(v) & VLOG_F_TYPE_PARAM)
      && vlog_has_value(v);
}

bool is_twostate_type(vlog_node_t dt)
{
   switch (vlog_kind(dt)) {
   case V_TYPE_DECL:
   case V_ENUM_DECL:
      return is_twostate_type(vlog_type(dt));
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const int ndecls = vlog_decls(dt);
         for (int i = 0; i < ndecls; i++) {
            if (!is_twostate_type(vlog_type(vlog_decl(dt, i))))
               return false;
         }

         return true;
      }
   case V_DATA_TYPE:
      switch (vlog_subkind(dt)) {
      case DT_BIT:
      case DT_INT:
      case DT_SHORTINT:
      case DT_LONGINT:
      case DT_BYTE:
      case DT_SEMAPHORE:
      case DT_MAILBOX:
      case DT_PROCESS:
      case DT_CHANDLE:
         return true;
      default:
         return false;
      }
   default:
      return false;
   }
}

bool is_net_data_type(vlog_node_t dt)
{
   // True if a net can have this type, see 1800-2023 section 6.7.1

   switch (vlog_kind(dt)) {
   case V_TYPE_DECL:
   case V_ENUM_DECL:
      return is_dependent_type(dt) || is_net_data_type(vlog_type(dt));
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         if (vlog_flags(dt) & VLOG_F_PACKED)
            return !is_twostate_type(dt);

         const int ndecls = vlog_decls(dt);
         for (int i = 0; i < ndecls; i++) {
            if (!is_net_data_type(vlog_type(vlog_decl(dt, i))))
               return false;
         }

         return true;
      }
   case V_DATA_TYPE:
      if (vlog_has_type(dt))
         return is_net_data_type(vlog_type(dt));

      switch (vlog_subkind(dt)) {
      case DT_IMPLICIT:
      case DT_LOGIC:
      case DT_INTEGER:
      case DT_TIME:
         return true;
      default:
         return false;
      }
   default:
      return false;
   }
}

bool vlog_has_unpacked_dims(vlog_node_t dt)
{
   while (dt != NULL && vlog_kind(dt) == V_TYPE_DECL) {
      if (vlog_ranges(dt) > 0)
         return true;

      dt = vlog_type(dt);
   }

   return false;
}

vlog_node_t vlog_element_type(vlog_node_t dt, unsigned nth)
{
   // Type of the nth element or member of the data type if this is known

   if (dt == NULL)
      return NULL;

   switch (vlog_kind(dt)) {
   case V_TYPE_DECL:
      if (vlog_has_dynamic_dims(dt)) {
         const vlog_shape_t s = { .decl = dt, .skip = 1 };
         return make_shape_type(s, vlog_loc(dt), false);
      }
      return NULL;
   case V_STRUCT_DECL:
      return nth < vlog_decls(dt) ? vlog_decl(dt, nth) : NULL;
   case V_DATA_TYPE:
      if (vlog_ranges(dt) == 1 && vlog_has_type(dt))
         return vlog_type(dt);   // Array of structures
      else if (vlog_ranges(dt) > 1
               && (is_unpacked_dim(vlog_range(dt, 0)) || vlog_has_type(dt)
                   || vlog_subkind(dt) == DT_LOGIC
                   || vlog_subkind(dt) == DT_BIT
                   || is_implicit_data_type(dt))) {
         vlog_node_t sub = vlog_new(V_DATA_TYPE);
         vlog_set_loc(sub, vlog_loc(dt));
         vlog_set_subkind(sub, vlog_subkind(dt));
         vlog_set_flags(sub, vlog_flags(dt)
                        | (vlog_flags(vlog_range(dt, 0)) & VLOG_F_SIGNED));

         const int nranges = vlog_ranges(dt);
         for (int i = 1; i < nranges; i++)
            vlog_add_range(sub, vlog_range(dt, i));

         if (vlog_has_type(dt))
            vlog_set_type(sub, vlog_type(dt));

         return sub;
      }
      else
         return NULL;
   default:
      return NULL;
   }
}

vlog_node_t vlog_array_elem_type(vlog_node_t v)
{
   // Type of the elements of the value of an expression

   if (vlog_kind(v) == V_REF && vlog_has_ref(v)) {
      vlog_node_t d = vlog_ref(v);
      switch (vlog_kind(d)) {
      case V_VAR_DECL:
      case V_LOCAL_DECL:
      case V_NET_DECL:
         if (vlog_ranges(d) == 1 && vlog_unpacked_dims(d) == 1)
            return vlog_type(d);   // Has the name from the declaration
         break;
      default:
         break;
      }
   }

   vlog_node_t dt = vlog_value_type(v), elem = vlog_element_type(dt, 0);
   if (elem != NULL || dt == NULL || vlog_kind(dt) != V_DATA_TYPE
       || vlog_ranges(dt) != 1 || !is_unpacked_dim(vlog_range(dt, 0)))
      return elem;

   elem = vlog_new(V_DATA_TYPE);
   vlog_set_loc(elem, vlog_loc(dt));
   vlog_set_subkind(elem, vlog_subkind(dt));
   vlog_set_flags(elem, vlog_flags(dt)
                  | (vlog_flags(vlog_range(dt, 0)) & VLOG_F_SIGNED));
   return elem;
}

bool vlog_make_packed_array(vlog_node_t v, vlog_node_t elem)
{
   // Complete the type of a packed array which has only the ranges
   // between the name and the element type.  Returns false if a packed
   // array cannot have elements of this type.

   // Any type can be the element of an unpacked array
   const bool unpacked = type_unpacked_dims(v) == vlog_ranges(v);
   bool valid = unpacked || !vlog_has_unpacked_dims(elem);

   if (is_dependent_type(elem)) {
      // Completed when the type parameter has a value
      vlog_set_subkind(v, DT_LOGIC);
      vlog_set_flags(v, VLOG_F_TYPE_PARAM);
      vlog_set_type(v, elem);
      return valid;
   }

   vlog_node_t base = elem;
   while (vlog_kind(base) == V_TYPE_DECL || vlog_kind(base) == V_ENUM_DECL)
      base = vlog_type(base);

   if (unpacked) {
      vlog_node_t type = vlog_get_type(elem);
      if (type != NULL && vlog_kind(type) == V_ENUM_DECL) {
         vlog_set_subkind(v, is_twostate_type(elem) ? DT_BIT : DT_LOGIC);
         vlog_set_type(v, elem);
         return true;
      }
   }

   vlog_set_subkind(v, is_twostate_type(elem) ? DT_BIT : DT_LOGIC);

   // The elements are signed if the type is but the array as a whole is
   // not, see 1800-2023 section 7.4.1
   if (vlog_is_signed(elem))
      vlog_set_flags(vlog_range(v, vlog_ranges(v) - 1), VLOG_F_SIGNED);

   switch (vlog_kind(base)) {
   case V_DATA_TYPE:
      switch (vlog_subkind(base)) {
      case DT_LOGIC:
      case DT_BIT:
         break;
      case DT_INTEGER:
      case DT_INT:
      case DT_SHORTINT:
      case DT_LONGINT:
      case DT_BYTE:
         // Allowed only if this is the base type of an enumeration
         valid &= base != vlog_get_type(elem);
         break;
      case DT_IMPLICIT:
      case DT_TIME:
         valid = false;   // Unless this is an unpacked array
         break;
      default:
         vlog_set_subkind(v, vlog_subkind(base));   // Such as real
         valid = false;
         break;
      }

      vlog_set_type(v, vlog_has_type(base) ? vlog_type(base) : NULL);

      const int nranges = vlog_ranges(base);
      for (int i = 0; i < nranges; i++)
         vlog_add_range(v, vlog_range(base, i));
      break;
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      valid &= !!(vlog_flags(base) & VLOG_F_PACKED);
      vlog_set_type(v, elem);
      break;
   default:
      vlog_set_type(v, elem);
      valid = false;
      break;
   }

   return valid || unpacked;
}

static void add_array_dimension(vlog_node_t type, vlog_node_t dim)
{
   // The dimension is copied as it may belong to a declaration in another
   // library unit

   vlog_node_t r = vlog_new(V_DIMENSION);
   vlog_set_loc(r, vlog_loc(dim));
   vlog_set_subkind(r, vlog_subkind(dim));

   if (vlog_has_left(dim)) {
      vlog_set_left(r, vlog_left(dim));
      vlog_set_right(r, vlog_right(dim));
   }

   if (vlog_has_type(dim))
      vlog_set_type(r, vlog_type(dim));

   vlog_add_range(type, r);
}

static vlog_node_t make_array_type(vlog_node_t v, vlog_node_t type)
{
   // Complete an array type with the dimensions and elements of a named
   // type

   while (vlog_has_unpacked_dims(type)) {
      const int nranges = vlog_ranges(type);
      for (int i = 0; i < nranges; i++)
         add_array_dimension(v, vlog_range(type, i));

      type = vlog_type(type);
   }

   (void)vlog_make_packed_array(v, type);
   return v;
}

static int total_unpacked_dims(vlog_node_t v)
{
   const vlog_shape_t s = vlog_shape_of(v);
   if (s.decl != NULL && vlog_has_dynamic_dims(s.decl))
      return vlog_shape_unpacked(s);
   else
      return vlog_unpacked_dims(v);
}

bool vlog_is_spread(vlog_node_t type, vlog_node_t v)
{
   // True if the operand of an array concatenation is an array whose
   // elements are inserted

   const int ndims = total_unpacked_dims(v);
   if (ndims == 0 && vlog_kind(v) == V_PATTERN_EXPR && vlog_params(v) == 0)
      return true;

   return ndims > 0 && ndims == total_unpacked_dims(type);
}

void vlog_expand_dimensions(vlog_node_t v)
{
   // The unpacked dimensions of a variable are always in its declaration

   vlog_node_t type = vlog_type(v);
   if (vlog_has_dynamic_dims(type)) {
      const vlog_shape_t s = vlog_shape_of(type);
      const int ndims = vlog_shape_unpacked(s);
      for (int i = 0; i < ndims; i++)
         vlog_add_range(v, vlog_shape_dim(s, i));

      vlog_set_type(v, vlog_shape_leaf(s));
   }
   else if (vlog_kind(type) == V_DATA_TYPE && vlog_is_array(type)) {
      // Split the type of an array into the type of its elements
      const int nranges = vlog_ranges(type);
      int ndims = 0;
      for (; ndims < nranges; ndims++) {
         if (!is_unpacked_dim(vlog_range(type, ndims)))
            break;

         vlog_add_range(v, vlog_range(type, ndims));
      }

      if (vlog_has_type(type) && ndims == nranges)
         vlog_set_type(v, vlog_type(type));
      else {
         vlog_node_t elem = vlog_new(V_DATA_TYPE);
         vlog_set_loc(elem, vlog_loc(type));
         vlog_set_subkind(elem, vlog_subkind(type));
         vlog_set_flags(elem, vlog_flags(type)
                        | (vlog_flags(vlog_range(type, ndims - 1))
                           & VLOG_F_SIGNED));

         for (int i = ndims; i < nranges; i++)
            vlog_add_range(elem, vlog_range(type, i));

         if (vlog_has_type(type))
            vlog_set_type(elem, vlog_type(type));

         vlog_set_type(v, elem);
      }
   }
}

static vlog_node_t make_shape_type(vlog_shape_t s, const loc_t *loc,
                                   bool queue)
{
   // Type of the value of an object with a dynamic dimension after some
   // selects.  Dynamic dimensions are always kept in a type declaration.

   vlog_node_t leaf = vlog_shape_leaf(s);
   const int ndims = vlog_shape_unpacked(s);
   if (ndims == 0 && !queue)
      return vlog_get_type(leaf);

   vlog_node_t v = vlog_new(V_TYPE_DECL);
   vlog_set_loc(v, loc);
   vlog_set_ident(v, ident_new("type"));

   bool dynamic = queue;
   if (queue) {
      vlog_node_t r = vlog_new(V_DIMENSION);
      vlog_set_subkind(r, V_DIM_QUEUE);
      vlog_set_loc(r, loc);
      vlog_add_range(v, r);
   }

   for (int i = 0; i < ndims; i++) {
      vlog_node_t r = vlog_shape_dim(s, i);
      dynamic |= vlog_is_dynamic_dim(r);
      add_array_dimension(v, r);
   }

   if (dynamic) {
      vlog_set_type(v, leaf);
      return v;
   }

   vlog_node_t type = vlog_new(V_DATA_TYPE);
   vlog_set_loc(type, loc);

   for (int i = 0; i < ndims; i++)
      add_array_dimension(type, vlog_range(v, i));

   return make_array_type(type, leaf);
}

vlog_node_t vlog_queue_type(vlog_shape_t s, const loc_t *loc)
{
   // Type of a queue where the elements have the given type

   if (!vlog_has_dynamic_dims(s.decl)) {
      vlog_node_t v = vlog_new(V_TYPE_DECL);
      vlog_set_loc(v, loc);
      vlog_set_ident(v, ident_new("type"));
      vlog_set_type(v, s.decl);

      vlog_node_t r = vlog_new(V_DIMENSION);
      vlog_set_subkind(r, V_DIM_QUEUE);
      vlog_set_loc(r, loc);
      vlog_add_range(v, r);
      return v;
   }

   return make_shape_type(s, loc, true);
}

static vlog_node_t select_array_type(vlog_node_t type, int nselects,
                                     vlog_node_t slice)
{
   // Type of the part of an array which remains after some selects

   const int nunpacked = type_unpacked_dims(type);
   if (nselects >= nunpacked && slice == NULL)
      return NULL;

   vlog_node_t v = vlog_new(V_DATA_TYPE);
   vlog_set_loc(v, vlog_loc(type));
   vlog_set_subkind(v, vlog_subkind(type));
   vlog_set_flags(v, vlog_flags(type));

   if (vlog_has_type(type))
      vlog_set_type(v, vlog_type(type));

   if (slice != NULL) {
      vlog_node_t r = vlog_new(V_DIMENSION);
      vlog_set_loc(r, vlog_loc(slice));
      vlog_set_subkind(r, V_DIM_UNPACKED);

      int64_t width;
      if (vlog_subkind(slice) == V_RANGE_CONST) {
         vlog_set_left(r, vlog_left(slice));
         vlog_set_right(r, vlog_right(slice));
      }
      else if (vlog_get_const(vlog_right(slice), &width)) {
         vlog_node_t left = vlog_new(V_NUMBER);
         vlog_set_loc(left, vlog_loc(slice));
         vlog_set_number(left, number_from_int(0));

         vlog_node_t right = vlog_new(V_NUMBER);
         vlog_set_loc(right, vlog_loc(slice));
         vlog_set_number(right, number_from_int(width - 1));

         vlog_set_left(r, left);
         vlog_set_right(r, right);
      }
      else
         return NULL;

      vlog_add_range(v, r);
      nselects++;
   }

   const int nranges = vlog_ranges(type);
   for (int i = nselects; i < nranges; i++)
      vlog_add_range(v, vlog_range(type, i));

   return v;
}

vlog_node_t vlog_value_type(vlog_node_t v)
{
   // Like vlog_get_type but the type of an unpacked array has all the
   // dimensions of the object

   const vlog_shape_t s = vlog_shape_of(v);
   if (s.decl != NULL && vlog_has_dynamic_dims(s.decl)
       && (vlog_kind(v) != V_BIT_SELECT || vlog_is_element(v)
           || vlog_shape_unpacked(s) > 0)) {
      if (s.slice)
         return vlog_queue_type(vlog_shape_elem(s), vlog_loc(v));
      else
         return make_shape_type(s, vlog_loc(v), false);
   }

   switch (vlog_kind(v)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      if (vlog_unpacked_dims(v) > 0 && vlog_ranges(v) > 0) {
         vlog_node_t type = vlog_new(V_DATA_TYPE);
         vlog_set_loc(type, vlog_loc(v));

         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++)
            add_array_dimension(type, vlog_range(v, i));

         // The dimensions of the type were added to the object
         vlog_node_t elem = vlog_type(v);
         while (vlog_has_unpacked_dims(elem))
            elem = vlog_type(elem);

         return make_array_type(type, elem);
      }
      else
         return vlog_get_type(v);
   case V_TYPE_DECL:
      if (vlog_has_unpacked_dims(v)) {
         vlog_node_t type = vlog_new(V_DATA_TYPE);
         vlog_set_loc(type, vlog_loc(v));
         return make_array_type(type, v);
      }
      else
         return vlog_get_type(v);
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_USER_FCALL:
      return vlog_has_ref(v) ? vlog_value_type(vlog_ref(v)) : vlog_get_type(v);
   case V_BIT_SELECT:
      if (vlog_is_array(v))
         return select_array_type(vlog_value_type(vlog_value(v)),
                                  vlog_params(v), NULL);
      else {
         vlog_node_t type = vlog_get_type(v);
         if (type == NULL) {
            // Element of a packed array with more dimensions
            type = vlog_value_type(vlog_value(v));

            const int nparams = vlog_params(v);
            for (int i = 0; i < nparams && type != NULL; i++)
               type = vlog_element_type(type, 0);
         }

         return type;
      }
   case V_PART_SELECT:
      if (vlog_is_array(v))
         return select_array_type(vlog_value_type(vlog_value(v)), 0, v);
      else
         return NULL;
   case V_OP_ASSIGN:
      return vlog_value_type(vlog_target(v));
   case V_COND_EXPR:
      {
         vlog_node_t left = vlog_value_type(vlog_left(v));
         vlog_node_t right = vlog_value_type(vlog_right(v));
         if (left == NULL || right == NULL
             || vlog_kind(left) != V_CLASS_DECL
             || vlog_kind(right) != V_CLASS_DECL)
            return left ?: right;

         // The closest class which both extend, see 1800-2023 section 11.4.11
         vlog_node_t c = left;
         while (c != NULL && !vlog_is_derived(right, c))
            c = vlog_base_class(c);

         return c ?: left;
      }
   case V_STRUCT_DECL:
   case V_UNION_DECL:
   case V_ENUM_DECL:
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
   case V_DATA_TYPE:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_CLASS_NEW:
   case V_DYNAMIC_NEW:
   case V_CAST:
   case V_ARRAY_METHOD:
   case V_METHOD_CALL:
   case V_NULL:
   case V_PATTERN_EXPR:
      return vlog_get_type(v);
   default:
      return NULL;
   }
}

vlog_node_t vlog_pattern_type(vlog_node_t v)
{
   // Type of an assignment pattern which is assigned to V.  Unlike the
   // type of a value this is known for a part of a packed array too.

   vlog_node_t type = vlog_value_type(v);
   if (type != NULL || vlog_kind(v) != V_PART_SELECT)
      return type;

   vlog_node_t base = vlog_value_type(vlog_value(v));
   if (base != NULL && is_dependent_type(base))
      return NULL;

   vlog_node_t dt = vlog_new(V_DATA_TYPE);
   vlog_set_loc(dt, vlog_loc(v));
   vlog_set_subkind(dt, is_twostate_expr(vlog_value(v)) ? DT_BIT : DT_LOGIC);

   vlog_node_t r = vlog_new(V_DIMENSION);
   vlog_set_loc(r, vlog_loc(v));
   vlog_set_subkind(r, V_DIM_PACKED);

   if (vlog_subkind(v) == V_RANGE_CONST) {
      vlog_set_left(r, vlog_left(v));
      vlog_set_right(r, vlog_right(v));
   }
   else {
      vlog_node_t one = vlog_new(V_NUMBER);
      vlog_set_loc(one, vlog_loc(v));
      vlog_set_number(one, number_from_int(1));

      vlog_node_t left = vlog_new(V_BINARY);
      vlog_set_loc(left, vlog_loc(v));
      vlog_set_subkind(left, V_BINARY_MINUS);
      vlog_set_left(left, vlog_right(v));
      vlog_set_right(left, one);

      vlog_node_t right = vlog_new(V_NUMBER);
      vlog_set_loc(right, vlog_loc(v));
      vlog_set_number(right, number_from_int(0));

      vlog_set_left(r, left);
      vlog_set_right(r, right);
   }

   vlog_add_range(dt, r);

   if (base != NULL && vlog_kind(base) == V_DATA_TYPE) {
      // The other dimensions are those of the elements
      const int nranges = vlog_ranges(base);
      for (int i = 1; i < nranges; i++)
         vlog_add_range(dt, vlog_range(base, i));

      if (vlog_has_type(base))
         vlog_set_type(dt, vlog_type(base));
   }

   return dt;
}

void vlog_add_type_dimensions(vlog_node_t v, vlog_node_t dims)
{
   // Replace the type of an object by an array type where DIMS has the
   // dimensions which follow the name

   const int nranges = vlog_ranges(dims);
   if (nranges == 0 && !vlog_has_unpacked_dims(vlog_type(v)))
      return;

   bool dynamic = vlog_has_dynamic_dims(vlog_type(v));
   if (dynamic && nranges == 0)
      return;   // Named type

   for (int i = 0; i < nranges; i++)
      dynamic |= vlog_is_dynamic_dim(vlog_range(dims, i));

   if (dynamic) {

      vlog_node_t type = vlog_new(V_TYPE_DECL);
      vlog_set_loc(type, vlog_loc(dims));
      vlog_set_ident(type, ident_new("type"));
      vlog_set_type(type, vlog_type(v));

      for (int i = 0; i < nranges; i++)
         add_array_dimension(type, vlog_range(dims, i));

      vlog_set_type(v, type);
      return;
   }

   vlog_node_t type = vlog_new(V_DATA_TYPE);
   vlog_set_loc(type, vlog_loc(dims));

   for (int i = 0; i < nranges; i++)
      add_array_dimension(type, vlog_range(dims, i));

   vlog_set_type(v, make_array_type(type, vlog_type(v)));
}

bool is_implicit_data_type(vlog_node_t v)
{
   return vlog_kind(v) == V_DATA_TYPE && vlog_subkind(v) == DT_IMPLICIT;
}

static bool is_static_index(vlog_node_t v)
{
   // An index with the same value for the whole simulation, such as an
   // expression of parameters and genvars, see 1800-2023 section 11.5.3

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v))
         return false;

      switch (vlog_kind(vlog_ref(v))) {
      case V_ENUM_NAME:
      case V_GENVAR_DECL:
      case V_PARAM_DECL:
      case V_LOCALPARAM:
         return true;   // The value may not be known yet
      default:
         return vlog_is_const(v);
      }
   case V_BINARY:
      return is_static_index(vlog_left(v)) && is_static_index(vlog_right(v));
   case V_UNARY:
      return is_static_index(vlog_value(v));
   case V_CAST:
   case V_MEMBER_REF:
      return is_static_index(vlog_value(v));
   case V_COND_EXPR:
      return is_static_index(vlog_value(v))
         && is_static_index(vlog_left(v))
         && is_static_index(vlog_right(v));
   case V_BIT_SELECT:
      if (!is_static_index(vlog_value(v)))
         return false;
      break;
   case V_PART_SELECT:
      return is_static_index(vlog_value(v)) && is_static_index(vlog_left(v));
   case V_CONCAT:
      break;
   case V_SYS_FCALL:
      switch (vlog_subkind(v)) {
      case V_SYSTF_CLOG2:
      case V_SYSTF_SIGNED:
      case V_SYSTF_UNSIGNED:
      case V_SYSTF_ISUNKNOWN:
      case V_SYSTF_COUNTONES:
      case V_SYSTF_COUNTBITS:
      case V_SYSTF_ONEHOT:
      case V_SYSTF_ONEHOT0:
         break;
      default:
         // True if it depends only on the type
         return vlog_is_type_query(vlog_subkind(v));
      }
      break;
   case V_USER_FCALL:
      if (vlog_has_value(v) || !vlog_has_ref(v)
          || !(vlog_flags(vlog_ref(v)) & VLOG_F_CONST))
         return false;
      break;
   default:
      return vlog_is_const(v);
   }

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      if (!is_static_index(vlog_param(v, i)))
         return false;
   }

   return true;
}

vlog_node_t vlog_longest_static_prefix(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_HIER_REF:
      if (!vlog_has_ref(v))
         return v;
      // Fall-through
   case V_REF:
      switch (vlog_kind(vlog_ref(v))) {
      case V_PARAM_DECL:
      case V_LOCALPARAM:
      case V_LOCAL_DECL:
      case V_SPECPARAM:
      case V_GENVAR_DECL:
      case V_ENUM_NAME:
      case V_TYPE_DECL:
      case V_FUNC_DECL:
         return NULL;
      case V_TF_PORT_DECL:
         return vlog_is_ref_port(vlog_ref(v)) ? v : NULL;
      default:
         return v;
      }
   case V_BIT_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         vlog_node_t prefix = vlog_longest_static_prefix(value);

         if (prefix != value)
            return prefix;
         else if (vlog_is_dynamic(value))
            return prefix;   // Elements may be moved

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (!is_static_index(vlog_param(v, i)))
               return prefix;
         }

         return v;
      }
   case V_PART_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         vlog_node_t prefix = vlog_longest_static_prefix(value);

         if (prefix != value)
            return prefix;
         else if (vlog_is_dynamic(value))
            return prefix;

         if (!is_static_index(vlog_left(v)))
            return prefix;

         return v;
      }
   case V_MEMBER_REF:
      {
         vlog_node_t value = vlog_value(v);
         vlog_node_t prefix = vlog_longest_static_prefix(value);

         if (prefix != value)
            return prefix;

         return v;
      }
   case V_NUMBER:
      return NULL;
   default:
      fatal_at(vlog_loc(v), "cannot calculate longest static prefix");
   }
}

bool vlog_watch_array(vlog_node_t v)
{
   // Called for a reference to an object which is not stored in a signal
   // and is used in an event control.  Returns false if processes cannot
   // wait for a change of the value.

   assert(vlog_kind(v) == V_REF);

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) != V_VAR_DECL || !vlog_is_dynamic(v))
      return false;

   const vlog_flags_t flags = vlog_flags(d);
   if (flags & (VLOG_F_PACKAGE | VLOG_F_MEMBER))
      return false;

   if (!(flags & VLOG_F_WATCHED))
      vlog_set_flags(d, flags | VLOG_F_WATCHED);

   return true;
}

bool vlog_is_event_member(vlog_node_t v)
{
   // True for a named event in an object of a class.  The value of the
   // variable is different each time the event is triggered.

   while (vlog_kind(v) == V_BIT_SELECT)
      v = vlog_value(v);

   if (vlog_kind(v) != V_MEMBER_REF || !vlog_has_ref(v))
      return false;

   vlog_node_t d = vlog_ref(v);
   return vlog_kind(d) == V_VAR_DECL && (vlog_flags(d) & VLOG_F_EVENT);
}

typedef struct {
   hset_t *prefixes;
   bool    result;
} uses_objects_t;

static void uses_objects_cb(vlog_node_t v, void *context)
{
   uses_objects_t *uo = context;
   bool *result = &(uo->result);

   // The instance is selected when the wait starts
   if (uo->prefixes != NULL && hset_contains(uo->prefixes, v))
      return;

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         switch (vlog_kind(d)) {
         case V_VAR_DECL:
         case V_LOCAL_DECL:
         case V_TF_PORT_DECL:
            *result |= vlog_has_objects(d)
               || (vlog_has_handles(d)
                   && !(vlog_kind(d) == V_VAR_DECL
                        && (vlog_flags(d) & VLOG_F_WATCHED)));
            break;
         default:
            break;
         }
      }
      break;
   case V_USER_FCALL:
      *result |= vlog_has_ref(v)
         && vlog_kind(vlog_ref(v)) == V_FUNC_DECL
         && ((vlog_flags(vlog_ref(v)) & VLOG_F_METHOD)
             || (vlog_has_value(v) && vlog_is_virtual_ref(vlog_value(v))));
      break;
   case V_METHOD_CALL:
      *result |= vlog_is_queue_method(v);
      break;
   case V_HIER_REF:
      *result |= vlog_is_virtual_ref(v) && vlog_is_handle_object(vlog_ref(v));
      break;
   default:
      break;
   }
}

bool vlog_waits_for_objects(vlog_node_t v)
{
   // True if the value of the expression depends on dynamic arrays or
   // objects of a class which cannot resume a process when they change

   uses_objects_t uo = { .prefixes = vlog_virtual_prefixes(v) };
   vlog_visit(v, uses_objects_cb, &uo);

   if (uo.prefixes != NULL)
      hset_free(uo.prefixes);

   return uo.result;
}

bool vlog_equal_node(vlog_node_t a, vlog_node_t b)
{
   if (a == b)
      return true;

   const vlog_kind_t kind = vlog_kind(a);
   if (kind != vlog_kind(b))
      return false;

   switch (kind) {
   case V_NUMBER:
      {
         number_t an = vlog_number(a);
         number_t bn = vlog_number(b);

         return number_equal(an, bn);
      }
   case V_BINARY:
      return vlog_subkind(a) == vlog_subkind(b)
         && vlog_equal_node(vlog_left(a), vlog_left(b))
         && vlog_equal_node(vlog_right(a), vlog_right(b));
   case V_REF:
      if (!vlog_has_ref(a) || !vlog_has_ref(b))
         return true;   // Suppress cascading errors
      else
         return vlog_ref(a) == vlog_ref(b);
   case V_DATA_TYPE:
      {
         // An anonymous type given for a type parameter
         const int nranges = vlog_ranges(a);
         if (vlog_subkind(a) != vlog_subkind(b)
             || vlog_flags(a) != vlog_flags(b)
             || vlog_has_type(a) != vlog_has_type(b)
             || nranges != vlog_ranges(b))
            return false;
         else if (vlog_has_type(a)
                  && !vlog_equal_node(vlog_type(a), vlog_type(b)))
            return false;

         for (int i = 0; i < nranges; i++) {
            vlog_node_t ra = vlog_range(a, i), rb = vlog_range(b, i);
            if (vlog_subkind(ra) != vlog_subkind(rb)
                || vlog_flags(ra) != vlog_flags(rb)
                || !vlog_equal_node(vlog_left(ra), vlog_left(rb))
                || !vlog_equal_node(vlog_right(ra), vlog_right(rb)))
               return false;
         }

         return true;
      }
   case V_PARAM_ASSIGN:
      {
         // TODO: should handle parameter assignment in different order
         ident_t ia = vlog_has_ident(a) ? vlog_ident(a) : NULL;
         ident_t ib = vlog_has_ident(b) ? vlog_ident(b) : NULL;
         if (ia != ib)
            return false;

         vlog_node_t va = vlog_has_value(a) ? vlog_value(a) : NULL;
         vlog_node_t vb = vlog_has_value(b) ? vlog_value(b) : NULL;
         if (va == NULL && vb == NULL)
            return true;
         else if (va == NULL || vb == NULL)
            return false;
         else
            return vlog_equal_node(va, vb);
      }
   default:
      return false;
   }
}

uint32_t vlog_hash_node(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
      return number_hash(vlog_number(v));
   case V_REF:
      return vlog_hash_node(vlog_ref(v));
   case V_DATA_TYPE:
      return knuth_hash(vlog_subkind(v) + vlog_ranges(v));
   case V_PARAM_ASSIGN:
      {
         uint32_t h = 0;
         if (vlog_has_value(v))
            h ^= vlog_hash_node(vlog_value(v));
         if (vlog_has_ident(v))
            h ^= ident_hash(vlog_ident(v));
         return h;
      }
   default:
      return mix_bits_64((uintptr_t)v);
   }
}

vlog_node_t vlog_scale_delay(vlog_node_t v, uint64_t unit, uint64_t prec)
{
   // Convert a delay in units of UNIT femtoseconds to femtoseconds where
   // the value is only known during elaboration.  Conversion to an integer
   // rounds the delay to the precision.

   if (unit == 1)
      return v;

   assert(prec > 0 && unit % prec == 0);

   vlog_node_t left = vlog_new(V_NUMBER);
   vlog_set_number(left, number_from_int(63));

   vlog_node_t right = vlog_new(V_NUMBER);
   vlog_set_number(right, number_from_int(0));

   vlog_node_t r = vlog_new(V_DIMENSION);
   vlog_set_subkind(r, V_DIM_PACKED);
   vlog_set_left(r, left);
   vlog_set_right(r, right);

   vlog_node_t type = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(type, DT_LONGINT);
   vlog_add_range(type, r);
   vlog_set_loc(type, vlog_loc(v));

   vlog_node_t cast = vlog_new(V_CAST);
   vlog_set_type(cast, type);
   vlog_set_loc(cast, vlog_loc(v));

   const uint64_t factors[] = { unit / prec, prec };
   for (int i = 0; i < ARRAY_LEN(factors); i++) {
      vlog_node_t k = vlog_new(V_NUMBER);
      vlog_set_number(k, number_from_int(factors[i]));
      vlog_set_loc(k, vlog_loc(v));

      vlog_node_t mul = vlog_new(V_BINARY);
      vlog_set_subkind(mul, V_BINARY_TIMES);
      vlog_set_left(mul, v);
      vlog_set_right(mul, k);
      vlog_set_loc(mul, vlog_loc(v));

      if (i == 0) {
         vlog_set_value(cast, mul);
         v = cast;
      }
      else
         v = mul;
   }

   return v;
}

bool vlog_check_type_kind(vlog_node_t param, vlog_node_t type,
                          const loc_t *loc)
{
   // See 1800-2023 section 6.20.3

   const vlog_flags_t only = vlog_flags(param)
      & (VLOG_F_ONLY_ENUM | VLOG_F_ONLY_STRUCT | VLOG_F_ONLY_UNION
         | VLOG_F_ONLY_CLASS);

   if (only == 0 || is_dependent_type(type))
      return true;

   vlog_node_t dt = vlog_get_type(type);
   while (dt != NULL && vlog_kind(dt) == V_DATA_TYPE && vlog_has_type(dt)
          && vlog_ranges(dt) == 0)
      dt = vlog_get_type(vlog_type(dt));

   if (dt == NULL)
      return true;   // Was earlier error

   const char *what;
   vlog_kind_t want;
   switch (only) {
   case VLOG_F_ONLY_ENUM:
      want = V_ENUM_DECL;
      what = "an enumeration";
      break;
   case VLOG_F_ONLY_STRUCT:
      want = V_STRUCT_DECL;
      what = "a structure";
      break;
   case VLOG_F_ONLY_UNION:
      want = V_UNION_DECL;
      what = "a union";
      break;
   default:
      want = V_CLASS_DECL;
      what = "a class";
      break;
   }

   if (vlog_kind(dt) == want)
      return true;

   diag_t *d = diag_new(DIAG_ERROR, loc);
   diag_printf(d, "the value of type parameter %pQ must be %s",
               vlog_ident(param), what);
   if (vlog_loc(param) != loc && !loc_invalid_p(vlog_loc(param)))
      diag_hint(d, vlog_loc(param), "parameter declared here");
   diag_emit(d);
   return false;
}

vlog_node_t vlog_get_type(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_STRUCT_DECL:
   case V_UNION_DECL:
   case V_ENUM_DECL:
   case V_DATA_TYPE:
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return v;
   case V_TYPE_DECL:
      if (vlog_flags(v) & VLOG_F_TYPE_PARAM)
         return v;    // Not known until the parameter has a value
      // Fall-through
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_TF_PORT_DECL:
   case V_CLASS_NEW:
   case V_DYNAMIC_NEW:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_GENVAR_DECL:
   case V_ENUM_NAME:
   case V_CAST:
      return vlog_get_type(vlog_type(v));
   case V_FUNC_DECL:
      return vlog_has_type(v) ? vlog_get_type(vlog_type(v)) : NULL;
   case V_ARRAY_METHOD:
      return vlog_has_type(v) ? vlog_get_type(vlog_type(v)) : NULL;
   case V_MEMBER_REF:
      if (!vlog_has_ref(v)) {
         vlog_node_t prefix = vlog_get_type(vlog_value(v));
         return prefix != NULL && is_dependent_type(prefix) ? prefix : NULL;
      }
      // Fall-through
   case V_REF:
   case V_HIER_REF:
   case V_USER_FCALL:
      if (vlog_has_ref(v))
         return vlog_get_type(vlog_ref(v));
      else
         return NULL;
   case V_OP_ASSIGN:
      return vlog_get_type(vlog_target(v));
   case V_MOD_INST:
   case V_GATE_INST:
   case V_MOD_REF:
   case V_TASK_DECL:
   case V_USER_TCALL:
   case V_SYS_FCALL:
   case V_PART_SELECT:
   case V_CONCAT:
   case V_STREAM:
   case V_SPECPARAM:
      return NULL;
   case V_BIT_SELECT:
      {
         // Only a whole element of an array has a type that can be named
         vlog_node_t value = vlog_value(v);
         if (is_array_result(value))
            return vlog_is_element(v)
               ? vlog_get_type(vlog_shape_leaf(vlog_shape_of(v))) : NULL;
         else if (vlog_kind(value) == V_ARRAY_METHOD)
            return NULL;   // Part of a packed element
         else if (!vlog_has_ref(value)) {
            if (vlog_kind(value) == V_MEMBER_REF)
               return vlog_get_type(value);   // May be a dependent type

            return NULL;
         }

         const int nparams = vlog_params(v);

         vlog_node_t type = vlog_get_type(value);
         if (type == NULL)
            return NULL;
         else if (vlog_is_element(v))
            return type;
         else if (vlog_kind(type) == V_DATA_TYPE && vlog_has_type(type)
                  && nparams == vlog_max_selects(value) - 1)
            return vlog_get_type(vlog_type(type));
         else if (vlog_kind(type) == V_TYPE_DECL)
            return type;   // May be an array when the type is known
         else if (vlog_kind(type) == V_DATA_TYPE && is_dependent_type(type))
            return vlog_get_type(vlog_type(type));
         else
            return NULL;
      }
   case V_METHOD_CALL:
      switch (vlog_subkind(v)) {
      case V_METHOD_ENUM_FIRST:
      case V_METHOD_ENUM_LAST:
      case V_METHOD_ENUM_NEXT:
      case V_METHOD_ENUM_PREV:
      case V_METHOD_PROCESS_SELF:
         return vlog_get_type(vlog_value(v));
      default:
         return NULL;
      }
   case V_COND_EXPR:
      return vlog_value_type(v);
   case V_NUMBER:
   case V_STRING:
   case V_REAL:
   case V_UNARY:
   case V_BINARY:
   case V_INSIDE:
      return NULL;
   case V_NULL:
   case V_PATTERN_EXPR:
      if (vlog_has_type(v))
         return vlog_type(v);
      else
         return NULL;
   default:
      CANNOT_HANDLE(v);
   }
}

// Returns NULL for a packed structure which is treated as a vector
// with range [size-1:0], see 1800-2023 section 7.2.1
vlog_node_t vlog_get_dim(vlog_node_t v, int n)
{
   switch (vlog_kind(v)) {
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
      {
         vlog_node_t decl = vlog_ref(v), dt = vlog_type(decl);

         if (vlog_has_dynamic_dims(decl))
            return vlog_shape_dim(vlog_shape_of(v), n);

         while (vlog_kind(dt) == V_TYPE_DECL || vlog_kind(dt) == V_ENUM_DECL)
            dt = vlog_type(dt);

         const bool is_struct = vlog_kind(dt) != V_DATA_TYPE;

         switch (vlog_kind(decl)) {
         case V_NET_DECL:
         case V_VAR_DECL:
         case V_PORT_DECL:
         case V_LOCAL_DECL:
         case V_PARAM_DECL:
         case V_LOCALPARAM:
            {
               const int nunpacked = vlog_ranges(decl);
               assert(is_struct || n <= vlog_ranges(dt) + nunpacked);

               if (n < nunpacked)
                  return vlog_range(decl, n);

               n -= nunpacked;
            }
            break;
         default:
            break;
         }

         if (is_struct || n >= vlog_ranges(dt))
            return NULL;
         else
            return vlog_range(dt, n);
      }
   case V_BIT_SELECT:
      return vlog_get_dim(vlog_value(v), vlog_params(v) + n);
   case V_ARRAY_METHOD:
   case V_USER_FCALL:
      if (is_array_result(v)
          || (vlog_kind(v) == V_ARRAY_METHOD && vlog_has_type(v)))
         return vlog_shape_dim(vlog_shape_of(v), n);
      // Fall-through
   default:
      CANNOT_HANDLE(v);
   }
}

unsigned vlog_enum_name_width(vlog_node_t v)
{
   // Number of bits needed for the longest name of an enumeration

   assert(vlog_kind(v) == V_ENUM_DECL);

   size_t max = 1;
   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++)
      max = MAX(max, ident_len(vlog_ident(vlog_decl(v, i))));

   return max * 8;
}

static vlog_node_t slice_index(vlog_node_t v, vlog_node_t dim, unsigned pos)
{
   // Index expression for an element counted from the right bound

   int64_t left = pos, right = 0;
   if (dim != NULL && !vlog_bounds(dim, &left, &right))
      return NULL;

   vlog_node_t n = vlog_new(V_NUMBER);
   vlog_set_loc(n, vlog_loc(v));
   vlog_set_number(n, number_from_int(left < right ? right - pos
                                      : right + pos));
   return n;
}

static vlog_node_t slice_concat(vlog_node_t v, unsigned low, unsigned width)
{
   const int nparams = vlog_params(v);

   int64_t repeat = 1;
   if (vlog_has_value(v) && !vlog_get_const(vlog_value(v), &repeat))
      return NULL;

   unsigned total = 0;
   for (int i = 0; i < nparams; i++)
      total += vlog_width(vlog_param(v, i));

   vlog_node_t result = vlog_new(V_CONCAT);
   vlog_set_loc(result, vlog_loc(v));

   unsigned top = total * repeat;
   for (int64_t i = 0; i < repeat * nparams; i++) {
      vlog_node_t p = vlog_param(v, i % nparams);
      const unsigned pwidth = vlog_width(p);
      top -= pwidth;

      const unsigned from = MAX(low, top);
      const unsigned to = MIN(low + width, top + pwidth);
      if (from >= to)
         continue;

      vlog_node_t part = vlog_slice(p, from - top, to - from);
      if (part == NULL)
         return NULL;

      vlog_add_param(result, part);
   }

   return vlog_params(result) == 1 ? vlog_param(result, 0) : result;
}

static vlog_node_t slice_object(vlog_node_t v, unsigned low, unsigned width)
{
   vlog_node_t base = v;
   int nparams = 0;
   if (vlog_kind(v) == V_BIT_SELECT) {
      base = vlog_value(v);
      nparams = vlog_params(v);
   }

   if (!vlog_has_ref(base) || nparams >= vlog_max_selects(base))
      return NULL;

   const unsigned total = vlog_width(v);
   vlog_node_t dim = vlog_get_dim(v, 0);
   const unsigned nelems = dim == NULL ? total : vlog_size(dim);
   if (nelems == 0 || total % nelems != 0)
      return NULL;

   const unsigned stride = total / nelems;

   if (low % stride == 0 && width % stride == 0 && width > stride) {
      vlog_node_t left = slice_index(v, dim, (low + width) / stride - 1);
      vlog_node_t right = slice_index(v, dim, low / stride);
      if (left == NULL || right == NULL)
         return NULL;

      vlog_node_t part = vlog_new(V_PART_SELECT);
      vlog_set_subkind(part, V_RANGE_CONST);
      vlog_set_loc(part, vlog_loc(v));
      vlog_set_value(part, v);
      vlog_set_left(part, left);
      vlog_set_right(part, right);
      return part;
   }

   // Elements from left to right, usually only one
   vlog_node_t concat = vlog_new(V_CONCAT);
   vlog_set_loc(concat, vlog_loc(v));

   for (int pos = (low + width - 1) / stride; pos >= (int)(low / stride);
        pos--) {
      vlog_node_t index = slice_index(v, dim, pos);
      if (index == NULL)
         return NULL;

      vlog_node_t elem = vlog_new(V_BIT_SELECT);
      vlog_set_loc(elem, vlog_loc(v));
      vlog_set_value(elem, base);
      for (int i = 0; i < nparams; i++)
         vlog_add_param(elem, vlog_param(v, i));
      vlog_add_param(elem, index);

      const unsigned from = MAX(low, pos * stride);
      const unsigned to = MIN(low + width, (pos + 1) * stride);

      vlog_node_t part = vlog_slice(elem, from - pos * stride, to - from);
      if (part == NULL)
         return NULL;

      vlog_add_param(concat, part);
   }

   return vlog_params(concat) == 1 ? vlog_param(concat, 0) : concat;
}

static vlog_node_t slice_indexed(vlog_node_t v, vlog_node_t dim, unsigned low,
                                 unsigned width)
{
   // Select some of the elements of an indexed part select

   const unsigned nelems = vlog_size(v), total = vlog_width(v);
   if (nelems == 0 || total % nelems != 0)
      return NULL;

   const unsigned stride = total / nelems;
   if (low % stride != 0 || width % stride != 0)
      return NULL;

   // The base is the most significant element if the direction of the
   // select is not the same as the direction of the dimension
   const bool is_up = dim != NULL && vlog_is_up(dim);
   const bool is_pos = vlog_subkind(v) == V_RANGE_POS;
   const unsigned offset =
      (is_pos != is_up ? low : total - low - width) / stride;

   vlog_node_t adjust = vlog_new(V_NUMBER);
   vlog_set_loc(adjust, vlog_loc(v));
   vlog_set_number(adjust, number_from_int(offset));

   vlog_node_t base = vlog_new(V_BINARY);
   vlog_set_loc(base, vlog_loc(v));
   vlog_set_subkind(base, is_pos ? V_BINARY_PLUS : V_BINARY_MINUS);
   vlog_set_left(base, vlog_left(v));
   vlog_set_right(base, adjust);

   vlog_node_t count = vlog_new(V_NUMBER);
   vlog_set_loc(count, vlog_loc(v));
   vlog_set_number(count, number_from_int(width / stride));

   vlog_node_t part = vlog_new(V_PART_SELECT);
   vlog_set_loc(part, vlog_loc(v));
   vlog_set_subkind(part, vlog_subkind(v));
   vlog_set_value(part, vlog_value(v));
   vlog_set_left(part, base);
   vlog_set_right(part, count);
   return part;
}

vlog_node_t vlog_slice(vlog_node_t v, unsigned low, unsigned width)
{
   // Expression for some of the bits of another expression where bit zero
   // is the least significant one.  Returns NULL if there is no select or
   // concatenation of selects for these bits.

   if (low == 0 && width == vlog_width(v))
      return v;

   switch (vlog_kind(v)) {
   case V_CONCAT:
      return slice_concat(v, low, width);
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
   case V_BIT_SELECT:
      return slice_object(v, low, width);
   case V_PART_SELECT:
      {
         vlog_node_t value = vlog_value(v), dim = vlog_get_dim(value, 0);
         if (vlog_subkind(v) != V_RANGE_CONST)
            return slice_indexed(v, dim, low, width);

         int64_t left = 0, right = 0, index;
         if ((dim != NULL && !vlog_bounds(dim, &left, &right))
             || !vlog_get_const(vlog_right(v), &index))
            return NULL;

         const unsigned total = vlog_width(value);
         const unsigned nelems = dim == NULL ? total : vlog_size(dim);
         const int64_t pos = llabs(index - right);
         if (nelems == 0 || pos >= nelems)
            return NULL;

         return vlog_slice(value, pos * (total / nelems) + low, width);
      }
   default:
      return NULL;
   }
}

ident_t vlog_mod_ref_name(vlog_node_t v)
{
   ident_t id = vlog_ident(v);
   if (vlog_params(v) == 0)
      return id;

   // Name of a loop generate block
   int64_t index;
   if (!vlog_get_const(vlog_param(v, 0), &index)) {
      error_at(vlog_loc(vlog_param(v, 0)), "generate block index must be "
               "a constant expression");
      return NULL;
   }

   return ident_sprintf("%s[%"PRIi64"]", istr(id), index);
}

bool vlog_is_interface(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_MODULE:
   case V_INST_BODY:
      return !!(vlog_flags(v) & VLOG_F_INTERFACE);
   default:
      return false;
   }
}

vlog_node_t vlog_block_body(tree_t where)
{
   // The contents of a block for a Verilog instance or NULL

   if (tree_kind(where) != T_BLOCK || tree_decls(where) == 0)
      return NULL;

   tree_t hier = tree_decl(where, 0);
   if (tree_kind(hier) != T_HIER || !tree_has_ref(hier))
      return NULL;

   tree_t wrap = tree_ref(hier);
   return tree_kind(wrap) == T_VERILOG ? tree_vlog(wrap) : NULL;
}

unsigned vlog_path_terminal(vlog_node_t v, int64_t *left, int64_t *right)
{
   // Number of bits of a terminal of a module path and the indexes of the
   // first and the last, or VLOG_NO_INDEX if these do not have an index

   *left = *right = VLOG_NO_INDEX;

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v) || !vlog_has_type(vlog_ref(v)))
         return 1;
      else {
         vlog_node_t type = vlog_type(vlog_ref(v));
         if (vlog_kind(type) == V_DATA_TYPE && vlog_ranges(type) == 1
             && !vlog_bounds(vlog_range(type, 0), left, right))
            *left = *right = VLOG_NO_INDEX;

         return vlog_size(type);
      }

   case V_BIT_SELECT:
      if (vlog_params(v) != 1 || !vlog_get_const(vlog_param(v, 0), left))
         *left = VLOG_NO_INDEX;

      *right = *left;
      return 1;

   case V_PART_SELECT:
      {
         const unsigned size = vlog_size(v);
         const bool is_const = vlog_subkind(v) == V_RANGE_CONST;

         if (!vlog_get_const(vlog_left(v), left)
             || (is_const && !vlog_get_const(vlog_right(v), right)))
            *left = *right = VLOG_NO_INDEX;
         else if (!is_const) {
            // In the same direction as the range of the declaration
            const int64_t base = *left;
            const int64_t other = vlog_subkind(v) == V_RANGE_POS
               ? base + size - 1 : base - size + 1;

            int64_t dleft, dright;
            vlog_path_terminal(vlog_value(v), &dleft, &dright);

            const bool up = dleft < dright;
            *left = up ? MIN(base, other) : MAX(base, other);
            *right = up ? MAX(base, other) : MIN(base, other);
         }

         return size;
      }

   default:
      return 1;
   }
}

void vlog_condition_text(vlog_node_t v, text_buf_t *tb)
{
   // The text of an expression in the same form as that which is made from
   // the conditions in an SDF file, see p_expression in sdf-parse.c

   static const char *const binary[] = {
      [V_BINARY_OR] = "|", [V_BINARY_AND] = "&", [V_BINARY_PLUS] = "+",
      [V_BINARY_MINUS] = "-", [V_BINARY_TIMES] = "*", [V_BINARY_DIVIDE] = "/",
      [V_BINARY_MOD] = "%", [V_BINARY_LOG_EQ] = "==",
      [V_BINARY_LOG_NEQ] = "!=", [V_BINARY_CASE_EQ] = "===",
      [V_BINARY_CASE_NEQ] = "!==", [V_BINARY_LOG_OR] = "||",
      [V_BINARY_LOG_AND] = "&&", [V_BINARY_SHIFT_LL] = "<<",
      [V_BINARY_SHIFT_RL] = ">>", [V_BINARY_LT] = "<", [V_BINARY_GT] = ">",
      [V_BINARY_LEQ] = "<=", [V_BINARY_GEQ] = ">=", [V_BINARY_XOR] = "^",
      [V_BINARY_XNOR] = "~^",
   };

   static const char *const unary[] = {
      [V_UNARY_BITNEG] = "~", [V_UNARY_NOT] = "!", [V_UNARY_NEG] = "-",
      [V_UNARY_IDENTITY] = "+", [V_UNARY_AND] = "&", [V_UNARY_OR] = "|",
      [V_UNARY_XOR] = "^", [V_UNARY_NAND] = "~&", [V_UNARY_NOR] = "~|",
      [V_UNARY_XNOR] = "~^",
   };

   switch (vlog_kind(v)) {
   case V_REF:
      {
         tb_printf(tb, "\\%s ", istr(vlog_ident(v)));

         // The name of a bus always has a range in an SDF file
         int64_t left, right;
         vlog_path_terminal(v, &left, &right);

         if (left != VLOG_NO_INDEX)
            tb_printf(tb, "[%"PRIi64":%"PRIi64"]", left, right);
      }
      break;

   case V_NUMBER:
      {
         number_t n = vlog_number(v);
         if (!number_is_defined(n))
            tb_append(tb, '?');
         else if (number_width(n) == 1 && !number_signed(n))
            tb_printf(tb, "1'b%"PRIi64, number_integer(n));
         else if (number_width(n) == 32)
            tb_printf(tb, "%"PRIi64, number_integer(n));
         else
            tb_append(tb, '?');
      }
      break;

   case V_BIT_SELECT:
   case V_PART_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         if (vlog_kind(value) == V_REF)
            tb_printf(tb, "\\%s ", istr(vlog_ident(value)));
         else
            tb_append(tb, '?');

         int64_t left, right;
         vlog_path_terminal(v, &left, &right);

         if (left == VLOG_NO_INDEX)
            tb_cat(tb, "[?]");
         else if (vlog_kind(v) == V_BIT_SELECT)
            tb_printf(tb, "[%"PRIi64"]", left);
         else
            tb_printf(tb, "[%"PRIi64":%"PRIi64"]", left, right);
      }
      break;

   case V_BINARY:
      {
         const vlog_binary_t op = vlog_subkind(v);
         const char *str = op < ARRAY_LEN(binary) ? binary[op] : NULL;

         tb_append(tb, '(');
         vlog_condition_text(vlog_left(v), tb);
         tb_cat(tb, str ?: "?");
         vlog_condition_text(vlog_right(v), tb);
         tb_append(tb, ')');
      }
      break;

   case V_UNARY:
      {
         const vlog_unary_t op = vlog_subkind(v);
         const char *str = op < ARRAY_LEN(unary) ? unary[op] : NULL;

         tb_append(tb, '(');
         tb_cat(tb, str ?: "?");
         vlog_condition_text(vlog_value(v), tb);
         tb_append(tb, ')');
      }
      break;

   case V_COND_EXPR:
      tb_append(tb, '(');
      vlog_condition_text(vlog_value(v), tb);
      tb_append(tb, '?');
      vlog_condition_text(vlog_left(v), tb);
      tb_append(tb, ':');
      vlog_condition_text(vlog_right(v), tb);
      tb_append(tb, ')');
      break;

   case V_CONCAT:
      {
         tb_append(tb, '{');

         if (vlog_has_value(v)) {
            vlog_condition_text(vlog_value(v), tb);
            tb_append(tb, '{');
         }

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_condition_text(vlog_param(v, i), tb);
            tb_append(tb, ',');
         }

         if (vlog_has_value(v))
            tb_cat(tb, "},");

         tb_append(tb, '}');
      }
      break;

   default:
      tb_append(tb, '?');   // Cannot be written in an SDF file
      break;
   }
}

vlog_node_t vlog_find_interface_port(tree_t where, ident_t id, int *nth)
{
   // Find the interface port with this name such as "b" or "b[1]" and the
   // position of the element in an array of interfaces

   vlog_node_t body = vlog_block_body(where);
   if (body == NULL || vlog_kind(body) != V_INST_BODY)
      return NULL;

   return vlog_body_interface_port(body, id, nth);
}

vlog_node_t vlog_body_interface_port(vlog_node_t body, ident_t id, int *nth)
{
   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) != V_INTERFACE_PORT)
         continue;
      else if (vlog_ranges(d) == 0) {
         if (vlog_ident(d) == id) {
            *nth = 0;
            return d;
         }
         continue;
      }
      else if (!ident_starts_with(id, vlog_ident(d)))
         continue;

      int64_t left, right;
      if (!vlog_bounds(vlog_range(d, 0), &left, &right))
         continue;

      const int nparams = vlog_params(d);
      for (int j = 0; j < nparams; j++) {
         const int64_t index = left < right ? left + j : left - j;
         if (ident_sprintf("%s[%"PRIi64"]", istr(vlog_ident(d)), index) == id) {
            *nth = j;
            return d;
         }
      }
   }

   return NULL;
}

tree_t vlog_find_block(tree_t where, ident_t id)
{
   const int nstmts = tree_stmts(where);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(where, i);
      if (tree_kind(s) == T_BLOCK && tree_ident(s) == id)
         return s;
   }

   // An interface port is another name for the instance it is connected to
   int nth;
   vlog_node_t port = vlog_find_interface_port(where, id, &nth);
   if (port != NULL && nth < vlog_params(port))
      return vlog_walk_mod_refs(vlog_param(port, nth), tree_container(where));

   return NULL;
}

static bool declares_subroutine(tree_t where, ident_t id)
{
   const int ndecls = tree_decls(where);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(where, i);
      if (tree_kind(d) != T_VERILOG)
         continue;

      vlog_node_t vd = tree_vlog(d);
      const vlog_kind_t kind = vlog_kind(vd);
      if ((kind == V_FUNC_DECL || kind == V_TASK_DECL) && vlog_ident(vd) == id)
         return true;
   }

   return false;
}

static bool declares_object(tree_t where, ident_t id)
{
   const int ndecls = tree_decls(where);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(where, i);
      if (tree_ident(d) != id)
         continue;

      vlog_node_t vd =
         tree_kind(d) == T_VERILOG ? tree_vlog(d) : NULL;
      return vd != NULL && vlog_kind(vd) == V_VAR_DECL
         && vlog_has_objects(vd);
   }

   return false;
}

tree_t vlog_find_first_block(tree_t where, vlog_node_t v)
{
   // Find the first component of a hierarchical name in one scope.  This
   // may also be the name of the module: see 1800-2023 section 23.8.

   ident_t id = vlog_mod_ref_name(v);
   if (id == NULL)
      return NULL;

   if (vlog_is_upward_call(v)) {
      ident_t name = ident_until(id, '(');
      return tree_kind(where) == T_BLOCK && declares_subroutine(where, name)
         ? where : NULL;
   }

   tree_t b = vlog_find_block(where, id);
   if (b != NULL)
      return b;

   vlog_node_t body = vlog_block_body(where);
   if (body != NULL && vlog_kind(body) == V_INST_BODY
       && vlog_has_ident2(body) && vlog_ident2(body) == id)
      return where;

   return NULL;
}

bool vlog_is_upward_call(vlog_node_t v)
{
   // The name "f()" stands for the nearest enclosing scope which declares
   // the subroutine: see 1800-2023 section 23.8.1

   ident_t id = vlog_ident(v);
   return ident_char(id, ident_len(id) - 1) == ')';
}

bool vlog_scope_has_mod_ref(vlog_node_t v, tree_t where)
{
   assert(vlog_kind(v) == V_MOD_REF);

   while (vlog_has_value(v))
      v = vlog_value(v);

   return vlog_find_first_block(where, v) != NULL;
}

tree_t vlog_walk_mod_refs(vlog_node_t v, tree_t where)
{
   assert(vlog_kind(v) == V_MOD_REF);

   const bool first = !vlog_has_value(v);
   if (!first && (where = vlog_walk_mod_refs(vlog_value(v), where)) == NULL)
      return NULL;

   ident_t id = vlog_mod_ref_name(v);
   if (id == NULL)
      return NULL;

   tree_t b;
   if (!first)
      b = vlog_find_block(where, id);
   else if ((b = vlog_find_first_block(where, v)) == NULL
            && tree_kind(where) != T_ELAB) {
      // Not in this scope: look for a top-level instance
      b = vlog_find_first_block(tree_container(where), v);
   }

   if (b == NULL && first && vlog_is_upward_call(v))
      error_at(vlog_loc(v), "no visible declaration for %pQ",
               ident_until(id, '('));
   else if (b == NULL && tree_kind(where) == T_BLOCK
            && declares_object(where, id))
      error_at(vlog_loc(v), "sorry, the members of object %pQ cannot be used "
               "in another instance", id);
   else if (b == NULL)
      error_at(vlog_loc(v), "cannot find %pQ in hierarchical identifier", id);

   return b;
}

vlog_node_t vlog_split_array_type(vlog_node_t type, int ndims, vlog_node_t to)
{
   // Add the unpacked dimensions of an array type to a declaration and
   // return the type of the elements

   for (int i = 0; i < ndims; i++) {
      vlog_add_range(to, vlog_range(type, i));
   }

   vlog_node_t elem = type;
   for (int i = 0; i < ndims; i++) {
      vlog_node_t sub = vlog_element_type(elem, 0);
      if (sub == NULL) {
         sub = vlog_new(V_DATA_TYPE);
         vlog_set_loc(sub, vlog_loc(elem));
         vlog_set_subkind(sub, vlog_subkind(elem));
         vlog_set_flags(sub, vlog_flags(elem));
      }

      elem = sub;
   }

   return elem;
}

static bool is_twostate_expr(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
      return number_is_defined(vlog_number(v));
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_USER_FCALL:
      if (!vlog_has_ref(v))
         return false;

      switch (vlog_kind(vlog_ref(v))) {
      case V_VAR_DECL:
      case V_LOCAL_DECL:
      case V_TF_PORT_DECL:
      case V_FUNC_DECL:
         break;
      default:
         return false;
      }
      return vlog_has_type(vlog_ref(v))
         && is_twostate_type(vlog_type(vlog_ref(v)));
   case V_BIT_SELECT:
   case V_PART_SELECT:
      return is_twostate_expr(vlog_value(v));
   case V_CAST:
      return vlog_has_type(v)
         ? is_twostate_type(vlog_type(v)) : is_twostate_expr(vlog_value(v));
   case V_UNARY:
   case V_MIN_TYP_MAX:
      return is_twostate_expr(vlog_value(v));
   case V_BINARY:
   case V_COND_EXPR:
      return is_twostate_expr(vlog_left(v)) && is_twostate_expr(vlog_right(v));
   case V_OP_ASSIGN:
      return is_twostate_expr(vlog_target(v));
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (!is_twostate_expr(vlog_param(v, i)))
               return false;
         }

         return true;
      }
   default:
      return false;
   }
}

static vlog_node_t declared_type(vlog_node_t v)
{
   // The type in the declaration of the object if the expression is the
   // name of one

   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_USER_FCALL:
      if (!vlog_has_ref(v))
         return NULL;

      switch (vlog_kind(vlog_ref(v))) {
      case V_VAR_DECL:
      case V_NET_DECL:
      case V_PORT_DECL:
      case V_TF_PORT_DECL:
      case V_LOCAL_DECL:
      case V_FUNC_DECL:
         return vlog_has_type(vlog_ref(v)) ? vlog_value_type(v) : NULL;
      case V_PARAM_DECL:
      case V_LOCALPARAM:
         {
            // The type may be that of the value
            vlog_node_t dt = vlog_type(vlog_ref(v));
            if (vlog_kind(dt) == V_DATA_TYPE && vlog_subkind(dt) == DT_IMPLICIT
                && vlog_ranges(dt) == 0)
               return NULL;

            return vlog_value_type(v);
         }
      case V_ENUM_NAME:
         return vlog_type(vlog_ref(v));
      default:
         return NULL;
      }
   case V_BIT_SELECT:
   case V_PART_SELECT:
      {
         vlog_node_t prefix = declared_type(vlog_value(v));
         if (prefix == NULL)
            return NULL;

         // A bit of a predefined type or of a type which is not known yet
         vlog_node_t type = vlog_value_type(v);
         return type == prefix ? NULL : type;
      }
   case V_CAST:
      return vlog_subkind(v) == V_CAST_TYPE ? vlog_value_type(v) : NULL;
   case V_OP_ASSIGN:
      return declared_type(vlog_target(v));
   case V_PATTERN_EXPR:
      return vlog_value_type(v);
   case V_COND_EXPR:
      {
         vlog_node_t left = declared_type(vlog_left(v));
         vlog_node_t right = declared_type(vlog_right(v));
         if (left == NULL || right == NULL)
            return NULL;
         else if (vlog_is_array(v) || vlog_kind(left) == V_STRUCT_DECL)
            return left;
         else
            return NULL;
      }
   default:
      return NULL;
   }
}

static void uses_param_cb(vlog_node_t v, void *context)
{
   bool *result = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_has_ref(v)) {
         const vlog_kind_t kind = vlog_kind(vlog_ref(v));
         *result |= kind == V_PARAM_DECL || kind == V_LOCALPARAM;
      }
      break;
   case V_TYPE_DECL:
      *result |= !!(vlog_flags(v) & VLOG_F_TYPE_PARAM);
      break;
   default:
      break;
   }
}

static bool is_instance_type(vlog_node_t v, vlog_node_t type)
{
   // True for an object in an interface with a type that depends on the
   // parameters of the instance

   for (;; v = vlog_value(v)) {
      switch (vlog_kind(v)) {
      case V_HIER_REF:
         {
            bool result = false;
            vlog_visit(type, uses_param_cb, &result);
            return result;
         }
      case V_MEMBER_REF:
      case V_BIT_SELECT:
      case V_PART_SELECT:
         break;
      default:
         return false;
      }
   }
}

vlog_node_t vlog_type_of(vlog_node_t v)
{
   // The self-determined type of an expression, see 1800-2023 section 6.23

   const vlog_shape_t s = vlog_shape_of(v);
   if (s.decl != NULL && vlog_has_dynamic_dims(s.decl)
       && vlog_shape_unpacked(s) > 0)
      return vlog_value_type(v);

   vlog_node_t type = declared_type(v);
   const int ndims = type != NULL ? vlog_unpacked_dims(type) : 0;
   if (type != NULL && (ndims > 0 || !is_instance_type(v, type))) {
      if (ndims > 0) {
         vlog_node_t d = vlog_new(V_TYPE_DECL);
         vlog_set_loc(d, vlog_loc(v));
         vlog_set_ident(d, ident_new("type"));
         vlog_set_type(d, vlog_split_array_type(type, ndims, d));
         return d;
      }
      else if (vlog_kind(type) != V_DATA_TYPE
               || vlog_subkind(type) != DT_IMPLICIT)
         return type;

      vlog_node_t dt = vlog_new(V_DATA_TYPE);
      vlog_set_loc(dt, vlog_loc(v));
      vlog_set_subkind(dt, DT_LOGIC);
      vlog_set_flags(dt, vlog_flags(type));

      const int nranges = vlog_ranges(type);
      for (int i = 0; i < nranges; i++)
         vlog_add_range(dt, vlog_range(type, i));

      return dt;
   }

   vlog_node_t dt = vlog_new(V_DATA_TYPE);
   vlog_set_loc(dt, vlog_loc(v));

   if (vlog_is_string(v)) {
      vlog_set_subkind(dt, DT_STRING);
      return dt;
   }
   else if (vlog_is_real(v)) {
      vlog_set_subkind(dt, DT_REAL);
      return dt;
   }

   vlog_set_subkind(dt, is_twostate_expr(v) ? DT_BIT : DT_LOGIC);
   if (vlog_is_signed(v))
      vlog_set_flags(dt, VLOG_F_SIGNED);

   // The size may depend on parameters
   vlog_node_t bits = vlog_new(V_SYS_FCALL);
   vlog_set_ident(bits, well_known(W_DLR_BITS));
   vlog_set_subkind(bits, V_SYSTF_BITS);
   vlog_add_param(bits, v);
   vlog_set_loc(bits, vlog_loc(v));

   vlog_node_t one = vlog_new(V_NUMBER);
   vlog_set_number(one, number_from_int(1));
   vlog_set_loc(one, vlog_loc(v));

   vlog_node_t left = vlog_new(V_BINARY);
   vlog_set_subkind(left, V_BINARY_MINUS);
   vlog_set_left(left, bits);
   vlog_set_right(left, one);
   vlog_set_loc(left, vlog_loc(v));

   vlog_node_t right = vlog_new(V_NUMBER);
   vlog_set_number(right, number_from_int(0));
   vlog_set_loc(right, vlog_loc(v));

   vlog_node_t dim = vlog_new(V_DIMENSION);
   vlog_set_subkind(dim, V_DIM_PACKED);
   vlog_set_left(dim, left);
   vlog_set_right(dim, right);
   vlog_set_loc(dim, vlog_loc(v));

   vlog_add_range(dt, dim);
   return dt;
}

bool vlog_type_match(vlog_node_t a, vlog_node_t b)
{
   // See 1800-2023 section 6.22.1

   a = vlog_value_type(a);
   b = vlog_value_type(b);

   if (a != NULL && b != NULL
       && (vlog_has_dynamic_dims(a) || vlog_has_dynamic_dims(b)))
      return type_part_match(a, 0, b);

   if (a == b)
      return true;
   else if (a != NULL && b != NULL && vlog_kind(a) == V_VIRTUAL_TYPE
            && vlog_kind(b) == V_VIRTUAL_TYPE)
      return vlog_virtual_match(a, b);
   else if (a == NULL || b == NULL || vlog_kind(a) != vlog_kind(b)
            || vlog_kind(a) != V_DATA_TYPE)
      return false;
   else if (vlog_is_real(a) || vlog_is_real(b)) {
      const bool ashort = vlog_subkind(a) == DT_SHORTREAL;
      const bool bshort = vlog_subkind(b) == DT_SHORTREAL;
      if (!vlog_is_real(a) || !vlog_is_real(b) || ashort != bshort)
         return false;
   }
   else if (vlog_subkind(a) == DT_STRING || vlog_subkind(b) == DT_STRING
            || vlog_subkind(a) == DT_EVENT || vlog_subkind(b) == DT_EVENT) {
      if (vlog_subkind(a) != vlog_subkind(b))
         return false;
   }
   else if (vlog_is_chandle(a) || vlog_is_chandle(b)) {
      if (vlog_subkind(a) != vlog_subkind(b))
         return false;
   }
   else if (vlog_is_queue(a) || vlog_is_queue(b)) {
      if (vlog_subkind(a) != vlog_subkind(b)
          || vlog_has_value(a) != vlog_has_value(b))
         return false;
      else if (vlog_has_value(a)
               && !vlog_type_match(vlog_value(a), vlog_value(b)))
         return false;
   }
   else if (is_twostate_type(a) != is_twostate_type(b)
            || vlog_is_signed(a) != vlog_is_signed(b))
      return false;

   if (vlog_has_type(a) != vlog_has_type(b))
      return false;
   else if (vlog_has_type(a) && !vlog_type_match(vlog_type(a), vlog_type(b)))
      return false;

   // The predefined integer types match a vector with the same bits
   const int nranges = vlog_ranges(a);
   if (nranges != vlog_ranges(b)
       || vlog_unpacked_dims(a) != vlog_unpacked_dims(b))
      return false;

   for (int i = 0; i < nranges; i++) {
      vlog_node_t ar = vlog_range(a, i), br = vlog_range(b, i);
      if (vlog_subkind(ar) != vlog_subkind(br)
          || ((vlog_flags(ar) ^ vlog_flags(br)) & VLOG_F_SIGNED))
         return false;
      else if (vlog_is_assoc_dim(ar) && !vlog_same_keys(ar, br))
         return false;
      else if (vlog_is_dynamic_dim(ar))
         continue;

      int64_t aleft, aright, bleft, bright;
      if (!vlog_get_const(vlog_left(ar), &aleft)
          || !vlog_get_const(vlog_right(ar), &aright)
          || !vlog_get_const(vlog_left(br), &bleft)
          || !vlog_get_const(vlog_right(br), &bright)
          || aleft != bleft || aright != bright)
         return false;
   }

   return true;
}

static vlog_node_t next_type(vlog_node_t v)
{
   // Type of the elements after the dimensions of this node, or NULL if
   // it is not made of another type

   switch (vlog_kind(v)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      {
         vlog_node_t type = vlog_type(v);
         if (vlog_ranges(v) > 0) {
            // The dimensions of the type were added to the object
            while (vlog_has_unpacked_dims(type))
               type = vlog_type(type);
         }

         return type;
      }
   case V_TYPE_DECL:
      return vlog_type(v);
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
   case V_DATA_TYPE:
      return vlog_has_type(v) ? vlog_type(v) : NULL;
   default:
      return NULL;
   }
}

static vlog_node_t type_dimension(vlog_node_t v, int nth, vlog_node_t *base)
{
   // Does not allocate any nodes as it is also used when lowering

   for (; v != NULL; v = next_type(v)) {
      switch (vlog_kind(v)) {
      case V_VAR_DECL:
      case V_NET_DECL:
      case V_PORT_DECL:
      case V_LOCAL_DECL:
      case V_PARAM_DECL:
      case V_LOCALPARAM:
      case V_TYPE_DECL:
      case V_DATA_TYPE:
         {
            const int nranges = vlog_ranges(v);
            if (nth < nranges)
               return vlog_range(v, nth);

            nth -= nranges;
         }
         break;
      default:
         break;
      }

      *base = v;
   }

   return NULL;
}

bool vlog_same_declaration(vlog_node_t a, vlog_node_t b)
{
   // Each instance of an interface has its own copy of the structures
   // declared in it.  True if A and B are copies of the same declaration
   // and have the same size as far as this is known.

   if (a == b)
      return true;
   else if (is_dependent_type(a) || is_dependent_type(b))
      return true;   // Checked again when the type is known

   const vlog_kind_t kind = vlog_kind(a);
   if (kind != vlog_kind(b))
      return false;

   switch (kind) {
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const int ndecls = vlog_decls(a);
         if (ndecls != vlog_decls(b) || !loc_eq(vlog_loc(a), vlog_loc(b)))
            return false;

         for (int i = 0; i < ndecls; i++) {
            if (!vlog_same_declaration(vlog_decl(a, i), vlog_decl(b, i)))
               return false;
         }

         return true;
      }
   case V_ENUM_DECL:
      return loc_eq(vlog_loc(a), vlog_loc(b));
   case V_VAR_DECL:
   case V_TYPE_DECL:
   case V_DATA_TYPE:
      break;
   default:
      return false;
   }

   if (kind == V_DATA_TYPE ? vlog_subkind(a) != vlog_subkind(b)
       : vlog_ident(a) != vlog_ident(b))
      return false;

   const int nranges = vlog_ranges(a);
   if (nranges != vlog_ranges(b) || vlog_has_type(a) != vlog_has_type(b))
      return false;

   for (int i = 0; i < nranges; i++) {
      vlog_node_t ar = vlog_range(a, i), br = vlog_range(b, i);
      if (vlog_subkind(ar) != vlog_subkind(br))
         return false;
      else if (vlog_is_dynamic_dim(ar))
         continue;

      int64_t aleft, aright, bleft, bright;
      if (vlog_bounds(ar, &aleft, &aright) && vlog_bounds(br, &bleft, &bright)
          && (aleft != bleft || aright != bright))
         return false;
   }

   return !vlog_has_type(a) || vlog_same_declaration(vlog_type(a),
                                                     vlog_type(b));
}

static bool type_part_signed(vlog_node_t v, int skip, vlog_node_t base)
{
   // The sign of the elements of an array is kept in the last dimension
   // before those of the element

   vlog_node_t r, tmp;
   for (int i = MAX(0, skip - 1); (r = type_dimension(v, i, &tmp)); i++) {
      if (vlog_flags(r) & VLOG_F_SIGNED)
         return true;
   }

   if (!vlog_is_signed(base))
      return false;
   else if (skip == 0)
      return true;

   // A part of a signed vector is unsigned
   const int nranges =
      vlog_kind(base) == V_DATA_TYPE ? vlog_ranges(base) : 0;
   for (int i = 0; i < nranges; i++) {
      if (type_dimension(v, skip - 1, &tmp) == vlog_range(base, i))
         return false;
   }

   return true;
}

static bool type_part_match(vlog_node_t dt, int skip, vlog_node_t type)
{
   // True if the type of the parts of an object after selecting an element
   // in the first SKIP dimensions matches another type, see 1800-2023
   // section 6.22.1

   vlog_node_t abase = NULL, bbase = NULL;
   for (int i = 0;; i++) {
      vlog_node_t ar = type_dimension(dt, skip + i, &abase);
      vlog_node_t br = type_dimension(type, i, &bbase);

      if (ar == NULL && br == NULL)
         break;
      else if (ar == NULL || br == NULL
               || is_unpacked_dim(ar) != is_unpacked_dim(br))
         return false;
      else if (vlog_is_dynamic_dim(ar) || vlog_is_dynamic_dim(br)) {
         if (vlog_subkind(ar) != vlog_subkind(br))
            return false;
         else if (vlog_is_assoc_dim(ar) && !vlog_same_keys(ar, br))
            return false;

         continue;
      }

      int64_t aleft, aright, bleft, bright;
      if (!vlog_bounds(ar, &aleft, &aright)
          || !vlog_bounds(br, &bleft, &bright)
          || aleft != bleft || aright != bright)
         return false;
   }

   if (abase == bbase)
      return true;
   else if (abase != NULL && bbase != NULL
            && vlog_kind(abase) == V_VIRTUAL_TYPE
            && vlog_kind(bbase) == V_VIRTUAL_TYPE)
      return vlog_virtual_match(abase, bbase);
   else if (abase == NULL || bbase == NULL
            || vlog_kind(abase) != V_DATA_TYPE
            || vlog_kind(bbase) != V_DATA_TYPE)
      return false;

   const data_type_t akind = vlog_subkind(abase), bkind = vlog_subkind(bbase);

   if (vlog_is_real(abase) || vlog_is_real(bbase))
      return vlog_is_real(abase) && vlog_is_real(bbase)
         && (akind == DT_SHORTREAL) == (bkind == DT_SHORTREAL);

   switch (akind) {
   case DT_STRING:
   case DT_EVENT:
   case DT_CHANDLE:
      return akind == bkind;
   default:
      if (bkind == DT_STRING || bkind == DT_EVENT || bkind == DT_CHANDLE
          || vlog_is_queue(abase)
          || vlog_is_queue(bbase))
         return false;
   }

   return is_twostate_type(abase) == is_twostate_type(bbase)
      && type_part_signed(dt, skip, abase) == type_part_signed(type, 0, bbase);
}

bool vlog_has_type_keys(vlog_node_t v)
{
   // True if an assignment pattern has items like "int: 1"

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      if (vlog_has_left(item) && is_data_type(vlog_left(item)))
         return true;
   }

   return false;
}

vlog_node_t vlog_find_type_key(vlog_node_t v, vlog_node_t dt, int skip)
{
   // Item of an assignment pattern for a member or element of this type or
   // NULL if there is none.  The last one is used if several keys match, see
   // 1800-2023 section 10.9

   for (int i = vlog_params(v) - 1; i >= 0; i--) {
      vlog_node_t item = vlog_param(v, i);
      if (vlog_has_left(item) && is_data_type(vlog_left(item))
          && type_part_match(dt, skip, vlog_left(item)))
         return item;
   }

   return NULL;
}

static void format_type_range(vlog_node_t r, text_buf_t *tb)
{
   int64_t left, right;
   if (vlog_subkind(r) == V_DIM_UNSIZED)
      tb_cat(tb, "[]");
   else if (vlog_subkind(r) == V_DIM_QUEUE && !vlog_has_left(r))
      tb_cat(tb, "[$]");
   else if (vlog_subkind(r) == V_DIM_QUEUE && vlog_get_const(vlog_left(r), &left))
      tb_printf(tb, "[$:%"PRIi64"]", left);
   else if (vlog_is_assoc_dim(r)) {
      tb_append(tb, '[');
      if (vlog_has_type(r))
         vlog_type_name(vlog_type(r), tb);
      else
         tb_append(tb, '*');
      tb_append(tb, ']');
   }
   else if (vlog_bounds(r, &left, &right))
      tb_printf(tb, "[%"PRIi64":%"PRIi64"]", left, right);
   else
      tb_cat(tb, "[?]");
}

void vlog_dimension_name(vlog_node_t r, text_buf_t *tb)
{
   format_type_range(r, tb);
}

static void format_enum_name(vlog_node_t d, vlog_node_t type, text_buf_t *tb)
{
   tb_istr(tb, vlog_ident(d));

   int64_t value;
   if (vlog_has_value(d) && vlog_get_const(vlog_value(d), &value))
      tb_printf(tb, "=%u'%sd%"PRIi64, vlog_size(type),
                vlog_is_signed(type) ? "s" : "", value);
}

static void format_packed_type(vlog_node_t v, text_buf_t *tb)
{
   switch (vlog_kind(v)) {
   case V_TYPE_DECL:
      format_packed_type(vlog_type(v), tb);
      break;
   case V_ENUM_DECL:
      {
         tb_cat(tb, "enum{");

         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++) {
            if (i > 0)
               tb_append(tb, ',');
            format_enum_name(vlog_decl(v, i), vlog_type(v), tb);
         }

         tb_append(tb, '}');
      }
      break;
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         tb_cat(tb, vlog_kind(v) == V_UNION_DECL ? "union" : "struct");
         if (vlog_flags(v) & VLOG_F_PACKED)
            tb_cat(tb, " packed");
         tb_append(tb, '{');

         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(v, i);
            vlog_type_name(vlog_type(d), tb);
            tb_append(tb, ' ');
            tb_istr(tb, vlog_ident(d));

            const int nranges = vlog_ranges(d);
            for (int j = 0; j < nranges; j++)
               format_type_range(vlog_range(d, j), tb);

            tb_append(tb, ';');
         }

         tb_append(tb, '}');
      }
      break;
   case V_CLASS_DECL:
      tb_printf(tb, "class %s", istr(vlog_ident(v)));
      break;
   case V_VIRTUAL_TYPE:
      tb_printf(tb, "virtual %s", istr(vlog_has_ref(v)
                                       ? vlog_ident2(vlog_ref(v))
                                       : vlog_ident(v)));
      if (vlog_has_ident2(v))
         tb_printf(tb, ".%s", istr(vlog_ident2(v)));
      break;
   case V_DATA_TYPE:
      {
         static const struct {
            const char *name;
            bool        atom;
            bool        issigned;
         } names[] = {
            [DT_LOGIC]     = { "logic", false, false },
            [DT_IMPLICIT]  = { "logic", false, false },
            [DT_BIT]       = { "bit", false, false },
            [DT_BYTE]      = { "byte", true, true },
            [DT_SHORTINT]  = { "shortint", true, true },
            [DT_INT]       = { "int", true, true },
            [DT_LONGINT]   = { "longint", true, true },
            [DT_INTEGER]   = { "integer", true, true },
            [DT_TIME]      = { "time", true, false },
            [DT_REAL]      = { "real", false, false },
            [DT_REALTIME]  = { "real", false, false },
            [DT_SHORTREAL] = { "shortreal", false, false },
            [DT_STRING]    = { "string", false, false },
            [DT_EVENT]     = { "event", false, false },
            [DT_SEMAPHORE] = { "semaphore", false, false },
            [DT_MAILBOX]   = { "mailbox", false, false },
            [DT_CHANDLE]   = { "chandle", false, false },
            [DT_PROCESS]   = { "process", false, false },
         };

         const data_type_t dt = vlog_subkind(v);
         const int nranges = vlog_ranges(v);

         if (vlog_has_type(v)) {
            // Packed array of another type: the ranges are before those of
            // the elements
            vlog_node_t elem = vlog_type(v);
            while (vlog_kind(elem) == V_TYPE_DECL)
               elem = vlog_type(elem);

            LOCAL_TEXT_BUF name = tb_new();
            format_packed_type(elem, name);

            const char *str = tb_get(name), *end = NULL;
            if (vlog_kind(elem) == V_DATA_TYPE)
               end = strchr(str, '[');
            if (end == NULL)
               end = str + strlen(str);

            tb_catn(tb, str, end - str);
            for (int i = 0; i < nranges; i++)
               format_type_range(vlog_range(v, i), tb);
            tb_cat(tb, end);
            break;
         }

         assert(dt < ARRAY_LEN(names) && names[dt].name != NULL);

         tb_cat(tb, names[dt].name);

         const bool issigned = !!(vlog_flags(v) & VLOG_F_SIGNED);
         if (!vlog_is_real(v) && issigned != names[dt].issigned
             && dt != DT_STRING && dt != DT_EVENT)
            tb_cat(tb, issigned ? " signed" : " unsigned");

         if (vlog_has_value(v)) {
            tb_cat(tb, "#(");
            vlog_type_name(vlog_value(v), tb);
            tb_append(tb, ')');
         }

         for (int i = 0; i < nranges && !names[dt].atom; i++)
            format_type_range(vlog_range(v, i), tb);
      }
      break;
   default:
      should_not_reach_here();
   }
}

void vlog_type_name(vlog_node_t type, text_buf_t *tb)
{
   // Result of the $typename function, see 1800-2023 section 20.6.1

   ident_t name = NULL;
   vlog_node_t elem = type;
   while (vlog_kind(elem) == V_TYPE_DECL) {
      vlog_node_t next = vlog_type(elem);
      if (vlog_kind(next) != V_TYPE_DECL && vlog_ranges(elem) == 0)
         name = vlog_ident(elem);
      elem = next;
   }

   format_packed_type(elem, tb);

   switch (vlog_kind(elem)) {
   case V_ENUM_DECL:
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      if (name != NULL)
         tb_istr(tb, name);
      break;
   default:
      break;
   }

   bool first = true;
   for (vlog_node_t it = type; vlog_kind(it) == V_TYPE_DECL;
        it = vlog_type(it)) {
      const int nranges = vlog_ranges(it);
      for (int i = 0; i < nranges; i++, first = false) {
         if (first)
            tb_append(tb, '$');
         format_type_range(vlog_range(it, i), tb);
      }
   }
}

bool vlog_is_queue(vlog_node_t v)
{
   // True for a semaphore, mailbox or process

   vlog_node_t type = vlog_get_type(v);
   if (type == NULL || vlog_kind(type) != V_DATA_TYPE || vlog_has_type(type))
      return false;

   const data_type_t dt = vlog_subkind(type);
   return dt == DT_SEMAPHORE || dt == DT_MAILBOX || dt == DT_PROCESS;
}

bool vlog_is_chandle(vlog_node_t v)
{
   // True for a pointer which is only used by foreign functions, see
   // 1800-2023 section 6.14

   vlog_node_t type = vlog_get_type(v);
   return type != NULL && vlog_kind(type) == V_DATA_TYPE
      && !vlog_has_type(type) && vlog_subkind(type) == DT_CHANDLE;
}

vlog_node_t vlog_dpi_call(vlog_node_t v)
{
   // The body of a function or task that is implemented in C or NULL

   switch (vlog_kind(v)) {
   case V_FUNC_DECL:
   case V_TASK_DECL:
      if (vlog_stmts(v) == 1) {
         vlog_node_t s = vlog_stmt(v, 0);
         if (vlog_kind(s) == V_DPI_CALL)
            return s;
      }
      return NULL;
   default:
      return NULL;
   }
}

bool vlog_is_queue_method(vlog_node_t v)
{
   return vlog_kind(v) == V_METHOD_CALL
      && vlog_subkind(v) >= V_METHOD_QUEUE_GET;
}

bool vlog_is_blocking_method(vlog_node_t v)
{
   if (!vlog_is_queue_method(v))
      return false;

   switch (vlog_subkind(v)) {
   case V_METHOD_QUEUE_GET:
   case V_METHOD_QUEUE_PEEK:
   case V_METHOD_QUEUE_PUT:
   case V_METHOD_KEY_GET:
   case V_METHOD_PROCESS_KILL:   // May be the active process
   case V_METHOD_PROCESS_AWAIT:
      return true;
   default:
      return false;
   }
}

vlog_node_t vlog_method_target(vlog_node_t v)
{
   // Returns the argument which is assigned by the method or NULL

   if (vlog_kind(v) == V_ARRAY_METHOD) {
      switch (vlog_subkind(v)) {
      case V_METHOD_ASSOC_FIRST:
      case V_METHOD_ASSOC_LAST:
      case V_METHOD_ASSOC_NEXT:
      case V_METHOD_ASSOC_PREV:
         return vlog_param(v, 0);   // The key which was found
      default:
         return vlog_is_array_update(v) ? vlog_value(v) : NULL;
      }
   }

   if (!vlog_is_queue_method(v) || vlog_params(v) == 0)
      return NULL;

   switch (vlog_subkind(v)) {
   case V_METHOD_QUEUE_GET:
   case V_METHOD_QUEUE_PEEK:
   case V_METHOD_QUEUE_TRY_GET:
   case V_METHOD_QUEUE_TRY_PEEK:
      return vlog_param(v, 0);
   default:
      return NULL;
   }
}

////////////////////////////////////////////////////////////////////////////////
// Variables of static subroutines

typedef struct {
   vlog_node_t  tf;
   vlog_node_t *decls;
   unsigned     count;     // At most 64
   uint64_t     keep;      // May be read before it is assigned
} static_flow_t;

typedef struct {
   static_flow_t *flow;
   uint64_t       mask;
} static_read_t;

typedef struct {
   vlog_node_t *items;
   unsigned     count;
   unsigned     limit;
} static_list_t;

static uint64_t flow_stmt(static_flow_t *f, vlog_node_t v, uint64_t mask);

static uint64_t flow_bit(static_flow_t *f, vlog_node_t d)
{
   for (unsigned i = 0; i < f->count; i++) {
      if (f->decls[i] == d)
         return UINT64_C(1) << i;
   }

   return 0;
}

static void flow_read_cb(vlog_node_t v, void *context)
{
   static_read_t *r = context;
   if (vlog_has_ref(v))
      r->flow->keep |= flow_bit(r->flow, vlog_ref(v)) & ~r->mask;
}

static void flow_read(static_flow_t *f, vlog_node_t v, uint64_t mask)
{
   static_read_t r = { .flow = f, .mask = mask };
   vlog_visit_only(v, flow_read_cb, &r, V_REF);
}

static void flow_exit(static_flow_t *f, uint64_t mask, bool has_result)
{
   // The result and the output arguments are read when the subroutine
   // returns

   if (!has_result)
      f->keep |= flow_bit(f, f->tf) & ~mask;

   const int nports = vlog_ports(f->tf);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(f->tf, i);
      if (vlog_kind(p) == V_LOCAL_DECL)
         continue;   // Formal of a let declaration
      else if (vlog_subkind(p) != V_PORT_INPUT)
         f->keep |= flow_bit(f, p) & ~mask;
   }
}

static uint64_t flow_target(static_flow_t *f, vlog_node_t v, uint64_t mask)
{
   switch (vlog_kind(v)) {
   case V_REF:
      return vlog_has_ref(v) ? mask | flow_bit(f, vlog_ref(v)) : mask;
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            mask = flow_target(f, vlog_param(v, i), mask);
         return mask;
      }
   case V_BIT_SELECT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            flow_read(f, vlog_param(v, i), mask);

         flow_target(f, vlog_value(v), mask);
         return mask;   // The rest of the variable is not changed
      }
   case V_PART_SELECT:
      flow_read(f, vlog_left(v), mask);
      flow_read(f, vlog_right(v), mask);
      flow_target(f, vlog_value(v), mask);
      return mask;
   case V_MEMBER_REF:
      flow_target(f, vlog_value(v), mask);
      return mask;
   default:
      flow_read(f, v, mask);
      return mask;
   }
}

static uint64_t flow_stmts(static_flow_t *f, vlog_node_t v, uint64_t mask)
{
   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++)
      mask = flow_stmt(f, vlog_stmt(v, i), mask);

   return mask;
}

static uint64_t flow_decls(static_flow_t *f, vlog_node_t v, uint64_t mask)
{
   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      if (vlog_kind(d) == V_LOCAL_DECL && vlog_has_value(d))
         flow_read(f, vlog_value(d), mask);
   }

   return mask;
}

static void flow_found_cb(vlog_node_t v, void *context)
{
   *(bool *)context = true;
}

static bool flow_contains(vlog_node_t v, vlog_kind_t kind)
{
   bool found = false;
   vlog_visit_only(v, flow_found_cb, &found, kind);
   return found;
}

static uint64_t flow_stmt(static_flow_t *f, vlog_node_t v, uint64_t mask)
{
   // Returns the set of variables that are certainly assigned after the
   // statement: everything if control never gets there

   switch (vlog_kind(v)) {
   case V_EMPTY:
      return mask;

   case V_BASSIGN:
      if (vlog_has_delay(v))
         flow_read(f, vlog_delay(v), mask);
      flow_read(f, vlog_value(v), mask);
      return flow_target(f, vlog_target(v), mask);

   case V_SEQ_BLOCK:
      {
         const uint64_t after =
            flow_stmts(f, v, flow_decls(f, v, mask));

         // Another path to the end of the block
         return flow_contains(v, V_DISABLE) ? mask : after;
      }

   case V_IF:
      {
         uint64_t after = ~UINT64_C(0), test = mask;
         bool has_else = false;

         const int nconds = vlog_conds(v);
         for (int i = 0; i < nconds; i++) {
            vlog_node_t c = vlog_cond(v, i);
            if (vlog_has_value(c))
               flow_read(f, vlog_value(c), test);
            else
               has_else = true;

            after &= flow_stmts(f, c, test);
         }

         return has_else ? after : after & mask;
      }

   case V_CASE:
      {
         flow_read(f, vlog_value(v), mask);

         uint64_t after = ~UINT64_C(0);
         bool has_default = false;

         const int nitems = vlog_stmts(v);
         for (int i = 0; i < nitems; i++) {
            vlog_node_t item = vlog_stmt(v, i);

            const int nparams = vlog_params(item);
            for (int j = 0; j < nparams; j++)
               flow_read(f, vlog_param(item, j), mask);

            has_default |= nparams == 0;
            after &= flow_stmts(f, item, mask);
         }

         return has_default ? after : after & mask;
      }

   case V_FOR_LOOP:
      {
         vlog_node_t init = vlog_left(v);
         mask = flow_stmts(f, init, flow_decls(f, init, mask));

         flow_read(f, vlog_value(v), mask);
         flow_stmts(f, v, mask);
         flow_stmts(f, vlog_right(v), mask);
         return mask;   // The body may not be executed
      }

   case V_WHILE:
   case V_DO_WHILE:
   case V_REPEAT:
   case V_FOREACH:
      flow_read(f, vlog_value(v), mask);
      flow_stmts(f, v, mask);
      return mask;

   case V_FOREVER:
      flow_stmts(f, v, mask);
      return mask;

   case V_RETURN:
      if (vlog_has_value(v))
         flow_read(f, vlog_value(v), mask);

      flow_exit(f, mask, vlog_has_value(v));
      return ~UINT64_C(0);

   case V_DISABLE:
      flow_exit(f, mask, false);
      return ~UINT64_C(0);

   case V_BREAK:
   case V_CONTINUE:
      return ~UINT64_C(0);

   default:
      // Every name in the statement is assumed to be read
      flow_read(f, v, mask);

      if (flow_contains(v, V_RETURN) || flow_contains(v, V_DISABLE))
         flow_exit(f, mask, false);

      return mask;
   }
}

static void static_list_add(static_list_t *list, vlog_node_t d)
{
   if (list->count == list->limit) {
      list->limit = MAX(16, list->limit * 2);
      list->items =
         xrealloc_array(list->items, list->limit, sizeof(vlog_node_t));
   }

   list->items[list->count++] = d;
}

static bool is_static_value(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
   case V_REAL:
      return true;
   case V_REF:
      return vlog_has_ref(v) && is_static_value(vlog_ref(v));
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      return vlog_has_value(v) && is_static_value(vlog_value(v));
   case V_ENUM_NAME:
      return true;
   case V_UNARY:
      return is_static_value(vlog_value(v));
   case V_BINARY:
      switch (vlog_subkind(v)) {
      case V_BINARY_DIVIDE:
      case V_BINARY_MOD:
      case V_BINARY_EXP:
         return false;   // Needs several blocks of code
      default:
         return is_static_value(vlog_left(v)) && is_static_value(vlog_right(v));
      }
   default:
      return false;
   }
}

bool vlog_is_static_init(vlog_node_t d)
{
   // True if the initial value of a variable in a subroutine or block is
   // only assigned once: see 1800-2023 section 6.21.  Other expressions are
   // evaluated each time as they may refer to automatic variables.

   return vlog_kind(d) == V_LOCAL_DECL
      && !(vlog_flags(d) & VLOG_F_AUTOMATIC)
      && vlog_has_value(d)
      && vlog_size(d) == 1
      && !vlog_is_dynamic(d)
      && !vlog_is_string(d)
      && !vlog_has_handles(d)
      && is_static_value(vlog_value(d));
}

static void static_locals_cb(vlog_node_t v, void *context)
{
   switch (vlog_kind(v)) {
   case V_TASK_DECL:
   case V_FUNC_DECL:
   case V_SEQ_BLOCK:
   case V_FORK:
      {
         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(v, i);
            if (vlog_kind(d) == V_LOCAL_DECL
                && !(vlog_flags(d) & VLOG_F_AUTOMATIC)
                && (!vlog_has_value(d) || vlog_is_static_init(d)))
               static_list_add(context, d);
         }
      }
      break;
   default:
      break;
   }
}

static void static_suspend_cb(vlog_node_t v, void *context)
{
   bool *suspends = context;

   switch (vlog_kind(v)) {
   case V_TIMING:
   case V_WAIT:
   case V_FORK:
      *suspends = true;
      break;
   case V_USER_TCALL:
      *suspends |= vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_TASK_DECL;
      break;
   case V_SYS_TCALL:
      {
         // The arguments are evaluated after the call has returned
         const char *name = istr(vlog_ident(v));
         *suspends |= strstr(name, "strobe") || strstr(name, "monitor");
      }
      break;
   case V_BASSIGN:
      *suspends |= vlog_has_delay(v);
      break;
   case V_METHOD_CALL:
      *suspends |= vlog_is_blocking_method(v);
      break;
   default:
      break;
   }
}

static void static_calls_cb(vlog_node_t v, void *context)
{
   if (vlog_has_ref(v)) {
      static_list_t *list = context;
      vlog_node_t d = vlog_ref(v);

      for (unsigned i = 0; i < list->count; i++) {
         if (list->items[i] == d)
            return;
      }

      static_list_add(list, d);
   }
}

static void may_suspend_cb(vlog_node_t v, void *context)
{
   static_list_t *list = context;

   switch (vlog_kind(v)) {
   case V_TIMING:
   case V_WAIT:
   case V_FORK:
   case V_EVENT_CONTROL:
   case V_METHOD_CALL:
      break;
   case V_BASSIGN:
      if (!vlog_has_delay(v))
         return;
      break;
   case V_USER_TCALL:
      if (vlog_has_ref(v)) {
         static_calls_cb(v, context);
         return;
      }
      break;
   default:
      return;
   }

   static_list_add(list, NULL);
}

bool vlog_may_suspend(vlog_node_t v)
{
   // True if a process may have to wait for something while it executes
   // the statement or one of the tasks called by it

   static_list_t list = {};
   vlog_visit(v, may_suspend_cb, &list);

   bool found = false;
   for (unsigned i = 0; !found && i < list.count; i++) {
      if (!(found = list.items[i] == NULL))
         vlog_visit(list.items[i], may_suspend_cb, &list);
   }

   free(list.items);
   return found;
}

bool vlog_has_samples(vlog_node_t d)
{
   // True if the value of a net or variable from before the current time
   // step is known so that it can be used in a concurrent assertion

   if (vlog_is_string(d) || vlog_is_dynamic(d) || vlog_has_handles(d)
       || vlog_is_handle_object(d) || vlog_is_real(d))
      return false;

   vlog_node_t dt = vlog_has_type(d) ? vlog_type(d) : NULL;
   if (dt == NULL)
      return false;
   else if (vlog_kind(dt) != V_DATA_TYPE)
      return true;

   switch (vlog_subkind(dt)) {
   case DT_EVENT:
   case DT_MAILBOX:
   case DT_PROCESS:
   case DT_SEMAPHORE:
      return false;
   default:
      return true;
   }
}

bool vlog_is_check(vlog_node_t v)
{
   // True for the processes made from a concurrent assertion

   if (vlog_kind(v) != V_ALWAYS)
      return false;

   vlog_node_t s0 = vlog_stmt(v, 0);
   if (vlog_kind(s0) == V_TIMING && vlog_stmts(s0) > 0) {
      s0 = vlog_stmt(s0, 0);

      const int nstmts = vlog_kind(s0) == V_SEQ_BLOCK ? vlog_stmts(s0) : 0;
      if (nstmts > 0)
         s0 = vlog_stmt(s0, nstmts - 1);
   }
   else if (vlog_kind(s0) == V_SEQ_BLOCK && vlog_stmts(s0) > 0)
      s0 = vlog_stmt(s0, 0);   // Added for the implicit event control

   return vlog_kind(s0) == V_CHECK;
}

static bool vlog_may_overlap(vlog_node_t tf)
{
   // True if a second call may start before the first one returns
   // or if the variables are used after the call has returned

   bool suspends = false;
   vlog_visit(tf, static_suspend_cb, &suspends);
   if (suspends)
      return true;

   static_list_t calls = {};
   vlog_visit_only(tf, static_calls_cb, &calls, V_USER_FCALL);
   vlog_visit_only(tf, static_calls_cb, &calls, V_USER_TCALL);

   bool found = false;
   for (unsigned i = 0; !found && i < calls.count; i++) {
      vlog_node_t d = calls.items[i];
      if (!(found = d == tf)) {
         vlog_visit_only(d, static_calls_cb, &calls, V_USER_FCALL);
         vlog_visit_only(d, static_calls_cb, &calls, V_USER_TCALL);
      }
   }

   free(calls.items);
   return found;
}

unsigned vlog_static_locals(vlog_node_t tf, vlog_node_t **list)
{
   // Find the variables, arguments and result of a static task or function
   // which must keep their value from one call to the next.  A variable
   // which is always assigned before it is read does not need this unless
   // several calls can be active at the same time.

   static_list_t all = {};

   *list = NULL;

   if (vlog_flags(tf) & VLOG_F_AUTOMATIC)
      return 0;

   const int nports = vlog_ports(tf);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(tf, i);
      if (!vlog_is_ref_port(p))
         static_list_add(&all, p);
   }

   if (vlog_kind(tf) == V_FUNC_DECL && vlog_has_type(tf))
      static_list_add(&all, tf);

   vlog_visit(tf, static_locals_cb, &all);

   if (vlog_may_overlap(tf)) {
      *list = all.items;
      return all.count;
   }

   unsigned nkeep = 0;
   for (unsigned base = 0; base < all.count; base += 64) {
      static_flow_t f = {
         .tf    = tf,
         .decls = all.items + base,
         .count = MIN(64, all.count - base),
      };

      uint64_t mask = 0;
      for (unsigned i = 0; i < f.count; i++) {
         vlog_node_t d = f.decls[i];
         if (vlog_kind(d) == V_TF_PORT_DECL
             && vlog_subkind(d) != V_PORT_OUTPUT)
            mask |= UINT64_C(1) << i;
      }

      mask = flow_stmts(&f, tf, flow_decls(&f, tf, mask));
      flow_exit(&f, mask, false);

      for (unsigned i = 0; i < f.count; i++) {
         if (f.keep & (UINT64_C(1) << i))
            all.items[nkeep++] = f.decls[i];
      }
   }

   *list = all.items;
   return nkeep;
}

vlog_node_t vlog_package_of(vlog_node_t d)
{
   // The package or compilation unit scope which contains a declaration

   object_arena_t *arena = object_arena(vlog_to_object(d));
   vlog_node_t root = vlog_from_object(arena_root(arena));
   assert(root != NULL);
   assert(vlog_kind(root) == V_PACKAGE || vlog_kind(root) == V_NAMESPACE);
   return root;
}

ident_t vlog_package_unit(vlog_node_t pack)
{
   // Name of the generated code which stores the variables

   return ident_sprintf("%s#vars", istr(vlog_ident(pack)));
}

bool vlog_is_package_var(vlog_node_t d)
{
   return vlog_kind(d) == V_VAR_DECL && (vlog_flags(d) & VLOG_F_PACKAGE);
}

bool vlog_has_package_vars(vlog_node_t pack)
{
   // True if anything declared in the package must be stored at run time

   const int ndecls = vlog_decls(pack);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(pack, i);
      switch (vlog_kind(d)) {
      case V_VAR_DECL:
         return true;
      case V_CLASS_DECL:
         if (!(vlog_flags(d) & VLOG_F_TEMPLATE))
            return true;
         break;
      case V_FUNC_DECL:
      case V_TASK_DECL:
         {
            vlog_node_t *list LOCAL = NULL;
            if (vlog_static_locals(d, &list) > 0)
               return true;
         }
         break;
      default:
         break;
      }
   }

   return false;
}

vlog_node_t vlog_base_class(vlog_node_t class)
{
   assert(vlog_kind(class) == V_CLASS_DECL);
   return vlog_has_type(class) ? vlog_type(class) : NULL;
}

bool vlog_is_derived(vlog_node_t class, vlog_node_t base)
{
   // True if the classes are the same or one extends the other

   for (; class != NULL; class = vlog_base_class(class)) {
      if (class == base)
         return true;
   }

   return false;
}

////////////////////////////////////////////////////////////////////////////////
// Virtual interfaces
//
// The value is the address of a table in the instance which has two words for
// each net, variable, function and task: the address of the object or of the
// code and its context.  The type has copies of the declarations if the
// interface has parameters, otherwise those in the interface are used.  The
// name of an instance used as a value is a reference to an object in it.

ident_t vlog_instance_value_name(void)
{
   return ident_new("$vif");
}

bool vlog_is_instance_value(vlog_node_t v)
{
   // True for the name of an instance of an interface used as a value

   return vlog_kind(v) == V_HIER_REF
      && vlog_ident(v) == vlog_instance_value_name();
}

bool vlog_is_virtual_ref(vlog_node_t v)
{
   // True for the name of an object selected from a virtual interface

   return vlog_kind(v) == V_HIER_REF && vlog_kind(vlog_value(v)) != V_MOD_REF;
}

bool vlog_is_virtual_init(vlog_node_t v)
{
   // True for the procedure made from the initial value of a variable which
   // depends on a virtual interface, see simp_var_decl.  This must run
   // before the procedures which use the variable.

   if (vlog_kind(v) != V_INITIAL || vlog_stmts(v) != 1)
      return false;

   const char *name = istr(vlog_ident(v));
   const size_t len = strlen(name);
   if (len <= 5 || strcmp(name + len - 5, "#init") != 0)
      return false;

   vlog_node_t s = vlog_stmt(v, 0);
   return vlog_kind(s) == V_BASSIGN
      && vlog_kind(vlog_target(s)) == V_REF
      && vlog_has_objects(vlog_ref(vlog_target(s)));
}

bool vlog_is_virtual_type(vlog_node_t v)
{
   return v != NULL && vlog_kind(v) == V_VIRTUAL_TYPE;
}

static void add_prefix_cb(vlog_node_t v, void *context)
{
   hset_insert(context, v);
}

static void find_prefix_cb(vlog_node_t v, void *context)
{
   if (vlog_is_virtual_ref(v)) {
      hset_t **set = context;
      if (*set == NULL)
         *set = hset_new(16);

      vlog_visit(vlog_value(v), add_prefix_cb, *set);
   }
}

hset_t *vlog_virtual_prefixes(vlog_node_t v)
{
   // The parts of an expression that select the instance for the objects of
   // virtual interfaces or NULL if there are none

   hset_t *set = NULL;
   vlog_visit_only(v, find_prefix_cb, &set, V_HIER_REF);
   return set;
}

vlog_node_t vlog_virtual_scope(vlog_node_t type)
{
   // The node with the declarations or NULL if these are not known

   assert(vlog_kind(type) == V_VIRTUAL_TYPE);

   if (vlog_decls(type) > 0)
      return type;
   else
      return vlog_has_ref(type) ? vlog_ref(type) : NULL;
}

static bool is_virtual_member(vlog_node_t d)
{
   switch (vlog_kind(d)) {
   case V_FUNC_DECL:
      if (!vlog_has_ident2(d))
         return false;   // Let declaration
      // Fall-through
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_TASK_DECL:
      // Not the methods of a class or a variable moved from a subroutine
      return strpbrk(istr(vlog_ident(d)), "#:") == NULL;
   default:
      return false;
   }
}

vlog_node_t vlog_virtual_member(vlog_node_t type, ident_t id)
{
   vlog_node_t scope = vlog_virtual_scope(type);
   if (scope == NULL)
      return NULL;

   const int ndecls = vlog_decls(scope);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(scope, i);
      switch (vlog_kind(d)) {
      case V_LOCALPARAM:
      case V_PARAM_DECL:
         if (vlog_ident(d) == id)
            return d;
         break;
      default:
         if (is_virtual_member(d) && vlog_ident(d) == id)
            return d;
         break;
      }
   }

   return NULL;
}

vlog_node_t vlog_modport_entry(vlog_node_t type, ident_t id,
                               vlog_node_t *modport)
{
   // Find a name in the modport of a virtual interface.  The modport is set
   // to NULL if the type does not have one.

   *modport = NULL;

   if (!vlog_has_ident2(type) || !vlog_has_ref(type))
      return NULL;

   vlog_node_t iface = vlog_ref(type);
   const int ndecls = vlog_decls(iface);
   for (int i = 0; i < ndecls && *modport == NULL; i++) {
      vlog_node_t d = vlog_decl(iface, i);
      if (vlog_kind(d) == V_MODPORT && vlog_ident(d) == vlog_ident2(type))
         *modport = d;
   }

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

int vlog_virtual_slot(vlog_node_t scope, ident_t id)
{
   // Position of a member in the table of an instance or the number of these
   // if the name is NULL.  Returns -1 if there is no such member.

   int pos = 0;
   const int ndecls = vlog_decls(scope);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(scope, i);
      if (!is_virtual_member(d))
         continue;
      else if (id != NULL && vlog_ident(d) == id)
         return pos;

      pos++;
   }

   return id == NULL ? pos : -1;
}

static vlog_node_t find_parameter(vlog_node_t scope, vlog_node_t param)
{
   const vlog_kind_t want =
      vlog_kind(param) == V_TYPE_DECL ? V_TYPE_DECL : V_LOCALPARAM;

   const int ndecls = vlog_decls(scope);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(scope, i);
      if (vlog_kind(d) == want && vlog_ident(d) == vlog_ident(param))
         return d;
   }

   return NULL;
}

static bool same_parameter(vlog_node_t a, vlog_node_t b);

static bool same_param_expr(vlog_node_t a, vlog_node_t b)
{
   // Compare expressions which may depend on other parameters of the same
   // interface

   if (vlog_kind(a) != vlog_kind(b))
      return false;

   switch (vlog_kind(a)) {
   case V_REF:
      {
         if (!vlog_has_ref(a) || !vlog_has_ref(b))
            return false;

         vlog_node_t ad = vlog_ref(a), bd = vlog_ref(b);
         if (ad == bd)
            return true;
         else if (vlog_ident(ad) != vlog_ident(bd)
                  || vlog_kind(ad) != vlog_kind(bd))
            return false;
         else if (vlog_kind(ad) == V_PARAM_DECL)
            return true;   // The values are compared separately
         else if (vlog_kind(ad) == V_LOCALPARAM || vlog_kind(ad) == V_TYPE_DECL)
            return same_parameter(ad, bd);
         else
            return false;
      }
   case V_UNARY:
      return vlog_subkind(a) == vlog_subkind(b)
         && same_param_expr(vlog_value(a), vlog_value(b));
   case V_BINARY:
      return vlog_subkind(a) == vlog_subkind(b)
         && same_param_expr(vlog_left(a), vlog_left(b))
         && same_param_expr(vlog_right(a), vlog_right(b));
   default:
      return vlog_equal_node(a, b);
   }
}

static bool same_param_type(vlog_node_t a, vlog_node_t b)
{
   if (vlog_type_match(a, b))
      return true;
   else if (vlog_kind(a) != V_DATA_TYPE || vlog_kind(b) != V_DATA_TYPE)
      return false;

   const int nranges = vlog_ranges(a);
   if (vlog_subkind(a) != vlog_subkind(b) || vlog_flags(a) != vlog_flags(b)
       || vlog_ranges(b) != nranges || vlog_has_type(a) != vlog_has_type(b))
      return false;
   else if (vlog_has_type(a) && !same_param_type(vlog_type(a), vlog_type(b)))
      return false;

   for (int i = 0; i < nranges; i++) {
      vlog_node_t ar = vlog_range(a, i), br = vlog_range(b, i);
      if (vlog_subkind(ar) != vlog_subkind(br)
          || !same_param_expr(vlog_left(ar), vlog_left(br))
          || !same_param_expr(vlog_right(ar), vlog_right(br)))
         return false;
   }

   return true;
}

static bool same_parameter(vlog_node_t a, vlog_node_t b)
{
   if (vlog_kind(a) == V_TYPE_DECL)
      return same_param_type(vlog_type(a), vlog_type(b));

   while (vlog_kind(a) == V_LOCALPARAM || vlog_kind(a) == V_REF)
      a = vlog_kind(a) == V_REF ? vlog_ref(a) : vlog_value(a);

   while (vlog_kind(b) == V_LOCALPARAM || vlog_kind(b) == V_REF)
      b = vlog_kind(b) == V_REF ? vlog_ref(b) : vlog_value(b);

   int64_t aval, bval;
   if (vlog_get_const(a, &aval) && vlog_get_const(b, &bval))
      return aval == bval;
   else if (vlog_kind(a) == V_REAL && vlog_kind(b) == V_REAL)
      return vlog_dval(a) == vlog_dval(b);
   else if (vlog_kind(a) != vlog_kind(b))
      return true;   // Not known yet: checked again during elaboration

   switch (vlog_kind(a)) {
   case V_NUMBER:
   case V_STRING:
      return number_equal(vlog_number(a), vlog_number(b));
   default:
      return true;
   }
}

bool vlog_same_interface(vlog_node_t type, vlog_node_t scope,
                         vlog_node_t *diff)
{
   // True if the parameters of a virtual interface have the same values as
   // in another one or in an instance

   if (!vlog_has_ref(type) || vlog_decls(type) == 0)
      return true;

   vlog_node_t iface = vlog_ref(type);
   const int ndecls = vlog_decls(iface);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t p = vlog_decl(iface, i);
      switch (vlog_kind(p)) {
      case V_PARAM_DECL:
         break;
      case V_TYPE_DECL:
         if ((vlog_flags(p) & VLOG_F_TYPE_PARAM) && !vlog_has_value(p))
            break;
         continue;
      default:
         continue;
      }

      vlog_node_t a = find_parameter(type, p), b = find_parameter(scope, p);
      if (a != NULL && b != NULL && !same_parameter(a, b)) {
         if (diff != NULL)
            *diff = b;
         return false;
      }
   }

   return true;
}

bool vlog_virtual_match(vlog_node_t a, vlog_node_t b)
{
   ident_t am = vlog_has_ident2(a) ? vlog_ident2(a) : NULL;
   ident_t bm = vlog_has_ident2(b) ? vlog_ident2(b) : NULL;

   return vlog_ident(a) == vlog_ident(b) && am == bm
      && vlog_same_interface(a, b, NULL);
}

static vlog_node_t find_enum_name(vlog_node_t type, ident_t id)
{
   for (;;) {
      switch (vlog_kind(type)) {
      case V_ENUM_DECL:
         {
            const int ndecls = vlog_decls(type);
            for (int i = 0; i < ndecls; i++) {
               vlog_node_t d = vlog_decl(type, i);
               if (vlog_ident(d) == id)
                  return d;
            }
         }
         return NULL;
      case V_TYPE_DECL:
      case V_DATA_TYPE:
         if (!vlog_has_type(type))
            return NULL;
         type = vlog_type(type);
         break;
      default:
         return NULL;
      }
   }
}

vlog_node_t vlog_class_member(vlog_node_t class, ident_t id,
                              vlog_node_t *owner)
{
   // Find a member in the class or those it extends.  Methods and static
   // members are declared elsewhere and the class has references to them.

   for (; class != NULL; class = vlog_base_class(class)) {
      *owner = class;

      const int ndecls = vlog_decls(class);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(class, i);
         if (vlog_ident(d) == id)
            return vlog_kind(d) == V_REF ? vlog_ref(d) : d;
      }

      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(class, i);
         switch (vlog_kind(d)) {
         case V_TYPE_DECL:
         case V_VAR_DECL:
            {
               vlog_node_t name = find_enum_name(vlog_type(d), id);
               if (name != NULL)
                  return name;
            }
            break;
         default:
            break;
         }
      }
   }

   return NULL;
}

bool vlog_is_package_block(tree_t block)
{
   // True if the block contains the variables of a Verilog package

   vlog_node_t body = vlog_block_body(block);
   return body != NULL && vlog_kind(body) == V_INST_BODY
      && (vlog_flags(body) & VLOG_F_PACKAGE);
}

#define TIME_UNIT_SHIFT 57

int64_t vlog_pack_time_scale(uint64_t unit, uint64_t precision)
{
   // Both are powers of ten femtoseconds up to 100 s, so there is space
   // for the exponent of the unit above the precision

   int64_t exp = 1;
   for (; unit >= 10; unit /= 10)
      exp++;

   return (exp << TIME_UNIT_SHIFT) | precision;
}

void vlog_unpack_time_scale(int64_t value, int64_t *unit, int64_t *precision)
{
   // The unit is zero if it was not stored

   *precision = value & ((INT64_C(1) << TIME_UNIT_SHIFT) - 1);
   *unit = 0;

   for (int exp = value >> TIME_UNIT_SHIFT; exp > 0; exp--)
      *unit = *unit == 0 ? 1 : *unit * 10;
}
