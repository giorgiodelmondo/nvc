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
#include "diag.h"
#include "hash.h"
#include "ident.h"
#include "jit/jit.h"
#include "mir/mir-node.h"
#include "mir/mir-unit.h"
#include "option.h"
#include "rt/vstring.h"
#include "printf.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
   mir_context_t *mir;
   jit_t         *jit;
   vlog_node_t    func;
   vlog_node_t    nonconst;
   hset_t        *funcdeps;
   hset_t        *prefixes;
   unsigned       later;
   const char    *scope;
   bool           retry;
   bool           anysize;   // Size of a dynamic array is not used
   bool           analysis;  // Before the design is elaborated
} fold_ctx_t;

typedef enum {
   FOLD_CONST,
   FOLD_POSSIBLE,
   FOLD_LATER,
   FOLD_NON_CONST,
} fold_state_t;

static fold_state_t get_fold_state(vlog_node_t v, fold_ctx_t *ctx);
static vlog_node_t vlog_fold_post_cb(vlog_node_t v, void *context);
static vlog_node_t fold_const_value(vlog_node_t v, fold_ctx_t *ctx);
static vlog_node_t fold_localparam(vlog_node_t v, fold_ctx_t *ctx);
static bool format_message(text_buf_t *tb, vlog_node_t call, int first,
                           fold_ctx_t *ctx);

static bool is_simple_sformatf(vlog_node_t v)
{
   // True if the result depends only on the values of the arguments.  The
   // first argument is the time scale.

   if (!icmp(vlog_ident(v), "$sformatf") || vlog_params(v) < 2)
      return false;

   vlog_node_t fmt = vlog_param(v, 1);
   if (vlog_kind(fmt) != V_STRING)
      return false;

   number_t n = vlog_number(fmt);
   for (int i = number_width(n) / 8 - 1; i >= 0; i--) {
      if (number_byte(n, i) != '%')
         continue;

      do {
         i--;
      } while (i >= 0 && isdigit_iso88591(number_byte(n, i)));

      if (i < 0 || strchr("%dhxobsc", number_byte(n, i)) == NULL)
         return false;
   }

   return true;
}

static fold_state_t get_size_state(vlog_node_t v, fold_ctx_t *ctx)
{
   // State of the argument of $bits which depends only on its type and
   // not on the value

   switch (vlog_kind(v)) {
   case V_REAL:
   case V_STRING:
   case V_NUMBER:
   case V_INSIDE:
      return FOLD_CONST;
   case V_DIMENSION:
      if (vlog_subkind(v) == V_DIM_PACKED
          || vlog_subkind(v) == V_DIM_UNPACKED) {
         fold_state_t left = get_fold_state(vlog_left(v), ctx);
         fold_state_t right = get_fold_state(vlog_right(v), ctx);
         return MAX(left, right);
      }
      else if (vlog_subkind(v) == V_DIM_SIZE)
         return get_fold_state(vlog_right(v), ctx);
      else if (vlog_is_dynamic_dim(v) && ctx->anysize)
         return FOLD_CONST;   // The size is not part of the type
      else {
         ctx->nonconst = NULL;
         return FOLD_NON_CONST;
      }
   case V_TYPE_DECL:
      if (vlog_flags(v) & VLOG_F_TYPE_PARAM) {
         // Object in an interface which has the type of a parameter
         ctx->later++;
         return FOLD_LATER;
      }
      // Fall-through
   case V_DATA_TYPE:
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
      {
         fold_state_t state = FOLD_CONST;
         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++)
            state = MAX(state, get_size_state(vlog_range(v, i), ctx));

         if (vlog_has_type(v))
            state = MAX(state, get_size_state(vlog_type(v), ctx));

         return state;
      }
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         fold_state_t state = FOLD_CONST;
         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++)
            state = MAX(state, get_size_state(vlog_decl(v, i), ctx));

         return state;
      }
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      {
         // An implicit type is replaced when the value is folded
         vlog_node_t dt = vlog_type(v);
         if (is_implicit_data_type(dt) && vlog_ranges(dt) == 0) {
            ctx->later++;
            return FOLD_LATER;
         }

         fold_state_t state = get_size_state(dt, ctx);
         const int nranges = vlog_ranges(v);
         for (int i = 0; i < nranges; i++)
            state = MAX(state, get_size_state(vlog_range(v, i), ctx));

         return state;
      }
   case V_GENVAR_DECL:
   case V_ENUM_DECL:
   case V_ENUM_NAME:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
      return get_size_state(vlog_type(v), ctx);
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
   case V_USER_FCALL:
      if (vlog_has_ref(v))
         return get_size_state(vlog_ref(v), ctx);

      ctx->later++;
      return FOLD_LATER;   // Hierarchical name not resolved yet
   case V_UNARY:
   case V_MIN_TYP_MAX:
   case V_BIT_SELECT:
   case V_METHOD_CALL:
      return get_size_state(vlog_value(v), ctx);
   case V_PREFIX:
   case V_POSTFIX:
   case V_OP_ASSIGN:
      return get_size_state(vlog_target(v), ctx);
   case V_BINARY:
   case V_COND_EXPR:
      return MAX(get_size_state(vlog_left(v), ctx),
                 get_size_state(vlog_right(v), ctx));
   case V_PART_SELECT:
      if (vlog_subkind(v) != V_RANGE_CONST)
         return MAX(get_size_state(vlog_value(v), ctx),
                    get_fold_state(vlog_right(v), ctx));
      return MAX(get_fold_state(vlog_left(v), ctx),
                 get_fold_state(vlog_right(v), ctx));
   case V_ARRAY_METHOD:
      return get_size_state(vlog_has_type(v) ? vlog_type(v) : vlog_left(v),
                            ctx);
   case V_PATTERN_EXPR:
      return get_size_state(vlog_type(v), ctx);
   case V_CAST:
      if (vlog_subkind(v) == V_CAST_TYPE)
         return get_size_state(vlog_type(v), ctx);
      else
         return get_fold_state(vlog_left(v), ctx);
   case V_SYS_FCALL:
      if (vlog_is_type_query(vlog_subkind(v)))
         return FOLD_CONST;   // Always an integer
      // Fall-through
   case V_CONCAT:
   case V_STREAM:
      {
         fold_state_t state = FOLD_CONST;
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            state = MAX(state, get_size_state(vlog_param(v, i), ctx));

         if (vlog_kind(v) == V_CONCAT && vlog_has_value(v))
            state = MAX(state, get_fold_state(vlog_value(v), ctx));

         return state;
      }
   default:
      ctx->nonconst = NULL;
      return FOLD_NON_CONST;
   }
}

static fold_state_t get_query_state(vlog_node_t v, fold_ctx_t *ctx)
{
   // State of the first argument of a function which depends on a type

   fold_state_t state;
   switch (vlog_subkind(v)) {
   case V_SYSTF_TYPE_MATCH:
      ctx->anysize = true;
      state = MAX(get_size_state(vlog_param(v, 0), ctx),
                  get_size_state(vlog_param(v, 1), ctx));
      break;
   case V_SYSTF_DIMENSIONS:
   case V_SYSTF_UNPACKED_DIMENSIONS:
   case V_SYSTF_TYPENAME:
      ctx->anysize = true;
      state = get_size_state(vlog_param(v, 0), ctx);
      break;
   default:
      if (!is_data_type(vlog_param(v, 0)) && vlog_is_string(vlog_param(v, 0)))
         state = get_fold_state(vlog_param(v, 0), ctx);
      else
         state = get_size_state(vlog_param(v, 0), ctx);
      break;
   }

   ctx->anysize = false;
   return state;
}

static fold_state_t get_type_state(vlog_node_t v, fold_ctx_t *ctx)
{
   // A value cannot be converted to a type until its size is known

   if (is_implicit_data_type(v) && vlog_ranges(v) == 0)
      return FOLD_CONST;   // Type of the value

   switch (get_size_state(v, ctx)) {
   case FOLD_POSSIBLE:
      ctx->later++;
      // Fall-through
   case FOLD_LATER:
      return FOLD_LATER;
   default:
      return FOLD_CONST;
   }
}

static fold_state_t get_fold_state(vlog_node_t v, fold_ctx_t *ctx)
{
   switch (vlog_kind(v)) {
   case V_REAL:
   case V_STRING:
   case V_NUMBER:
      return FOLD_CONST;
   case V_REF:
      {
         if (!vlog_has_ref(v))
            return FOLD_LATER;   // Was an earlier error

         vlog_node_t d = vlog_ref(v);
         switch (vlog_kind(d)) {
         case V_LOCALPARAM:
         case V_ENUM_NAME:
            if (get_type_state(vlog_type(d), ctx) != FOLD_CONST)
               return FOLD_LATER;
            else if (!vlog_has_value(d))
               return FOLD_CONST;   // Not yet passed to vlog_simp

            fold_state_t state = get_fold_state(vlog_value(d), ctx);
            if (state == FOLD_POSSIBLE && vlog_kind(d) == V_LOCALPARAM
                && vlog_ranges(d) == 0) {
               // The value was not known when the declaration was visited,
               // for example it calls a function which is declared later
               fold_localparam(d, ctx);
               state = get_fold_state(vlog_value(d), ctx);
            }

            return state;
         case V_PARAM_DECL:
         case V_GENVAR_DECL:
            ctx->later++;
            return FOLD_LATER;
         default:
            ctx->nonconst = d;
            return FOLD_NON_CONST;
         }
      }
   case V_HIER_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         switch (vlog_kind(d)) {
         case V_PARAM_DECL:
         case V_LOCALPARAM:
         case V_ENUM_NAME:
            // The value is known when the interface is elaborated
            ctx->later++;
            return FOLD_LATER;
         default:
            ctx->nonconst = d;
            return FOLD_NON_CONST;
         }
      }
      else {
         // May be a parameter if the prefix is an interface
         vlog_node_t prefix = vlog_value(v);
         while (vlog_has_value(prefix))
            prefix = vlog_value(prefix);

         if (vlog_has_ref(prefix)
             && (vlog_kind(vlog_ref(prefix)) == V_INTERFACE_PORT
                 || vlog_kind(vlog_ref(prefix)) == V_MOD_INST)) {
            ctx->later++;
            return FOLD_LATER;
         }

         ctx->nonconst = NULL;
         return FOLD_NON_CONST;
      }
   case V_BIT_SELECT:
      {
         fold_state_t state = get_fold_state(vlog_value(v), ctx);

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            state = MAX(state, get_fold_state(vlog_param(v, i), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_PART_SELECT:
      {
         fold_state_t value = get_fold_state(vlog_value(v), ctx);
         fold_state_t left = get_fold_state(vlog_left(v), ctx);
         fold_state_t right = get_fold_state(vlog_right(v), ctx);
         fold_state_t state = MAX(value, MAX(left, right));
         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_BINARY:
      {
         fold_state_t left = get_fold_state(vlog_left(v), ctx);
         fold_state_t right = get_fold_state(vlog_right(v), ctx);
         fold_state_t state = MAX(left, right);
         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_MIN_TYP_MAX:
      if (ctx->analysis) {
         ctx->later++;
         return FOLD_LATER;   // Selected by an option of the elaboration
      }
      // Fall-through
   case V_UNARY:
   case V_MEMBER_REF:
      {
         fold_state_t state = get_fold_state(vlog_value(v), ctx);
         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_METHOD_CALL:
      if (vlog_subkind(v) == V_METHOD_EVENT_TRIGGERED
          || vlog_is_queue_method(v))
         return FOLD_NON_CONST;
      else if (vlog_subkind(v) >= V_METHOD_STRING_LEN) {
         fold_state_t state = get_fold_state(vlog_value(v), ctx);
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            state = MAX(state, get_fold_state(vlog_param(v, i), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
      else {
         vlog_node_t value = vlog_value(v), type = vlog_get_type(value);
         if (type != NULL && is_dependent_type(type)) {
            ctx->later++;
            return FOLD_LATER;
         }

         assert(type != NULL && vlog_kind(type) == V_ENUM_DECL);

         const int ndecls = vlog_decls(type);
         for (int i = 0; i < ndecls; i++) {
            if (vlog_kind(vlog_value(vlog_decl(type, i))) != V_NUMBER) {
               ctx->later++;
               return FOLD_LATER;
            }
         }

         fold_state_t state = get_size_state(type, ctx);

         switch (vlog_subkind(v)) {
         case V_METHOD_ENUM_NEXT:
         case V_METHOD_ENUM_PREV:
         case V_METHOD_ENUM_NAME:
            state = MAX(state, get_fold_state(value, ctx));
            break;
         default:
            break;   // Depends only on the type
         }

         if (vlog_params(v) > 0)
            state = MAX(state, get_fold_state(vlog_param(v, 0), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_USER_FCALL:
      if (vlog_has_value(v)) {
         // A hierarchical function call is never a constant expression
         ctx->nonconst = NULL;
         return FOLD_NON_CONST;
      }
      else {
         vlog_node_t d = vlog_ref(v);
         const vlog_flags_t flags = vlog_flags(d);
         if (!(flags & VLOG_F_CONST)) {
            ctx->nonconst = d;
            return FOLD_NON_CONST;
         }
         else if (!(flags & VLOG_F_FOLDED)) {
            hset_insert(ctx->funcdeps, d);
            ctx->later++;
            return FOLD_LATER;
         }

         fold_state_t state = FOLD_CONST;
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            state = MAX(state, get_fold_state(vlog_param(v, i), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_SYS_FCALL:
      if (is_simple_sformatf(v)) {
         // Not in the list in the standard but often used for the string
         // parameters of an instance
         fold_state_t state = FOLD_CONST;
         const int nparams = vlog_params(v);
         for (int i = 1; i < nparams; i++)
            state = MAX(state, get_fold_state(vlog_param(v, i), ctx));

         if (state != FOLD_NON_CONST) {
            ctx->later++;   // Replaced by fold_sys_fcall
            return FOLD_LATER;
         }

         return state;
      }
      else {
         // See 1800-2023 section 11.2.1 for list of constant system functions
         switch (vlog_subkind(v)) {
         case V_SYSTF_TYPE_MATCH:
         case V_SYSTF_TYPENAME:
            {
               fold_state_t state = get_query_state(v, ctx);
               return state == FOLD_CONST ? FOLD_POSSIBLE : state;
            }
         case V_SYSTF_BITS:
         case V_SYSTF_SIZE:
         case V_SYSTF_LEFT:
         case V_SYSTF_RIGHT:
         case V_SYSTF_LOW:
         case V_SYSTF_HIGH:
         case V_SYSTF_INCREMENT:
         case V_SYSTF_DIMENSIONS:
         case V_SYSTF_UNPACKED_DIMENSIONS:
            {
               fold_state_t state = get_query_state(v, ctx);
               if (vlog_params(v) > 1)
                  state = MAX(state, get_fold_state(vlog_param(v, 1), ctx));

               return MAX(FOLD_POSSIBLE, state);
            }
         case V_SYSTF_ISUNKNOWN:
         case V_SYSTF_COUNTONES:
         case V_SYSTF_COUNTBITS:
         case V_SYSTF_ONEHOT:
         case V_SYSTF_ONEHOT0:
         case V_SYSTF_CLOG2:
         case V_SYSTF_SIGNED:
         case V_SYSTF_UNSIGNED:
         case V_SYSTF_RTOI:
         case V_SYSTF_SQRT:
         case V_SYSTF_CEIL:
         case V_SYSTF_FLOOR:
            break;
         default:
            ctx->nonconst = v;
            return FOLD_NON_CONST;
         }

         fold_state_t state = FOLD_CONST;
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            state = MAX(state, get_fold_state(vlog_param(v, i), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_PATTERN_EXPR:
      {
         if (!vlog_has_type(v)) {
            // The value of a parameter in an instance
            ctx->later++;
            return FOLD_LATER;
         }

         fold_state_t state = get_size_state(vlog_type(v), ctx);
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t item = vlog_param(v, i);
            state = MAX(state, get_fold_state(vlog_right(item), ctx));

            if (vlog_has_left(item) && is_data_type(vlog_left(item)))
               state = MAX(state, get_size_state(vlog_left(item), ctx));
         }

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_CAST:
      {
         if (vlog_subkind(v) == V_CAST_PATTERN)
            return FOLD_NON_CONST;

         fold_state_t state = get_fold_state(vlog_value(v), ctx);
         if (vlog_subkind(v) == V_CAST_WIDTH)
            state = MAX(state, get_fold_state(vlog_left(v), ctx));
         else if (vlog_subkind(v) == V_CAST_TYPE)
            state = MAX(state, get_type_state(vlog_type(v), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_COND_EXPR:
      {
         fold_state_t value = get_fold_state(vlog_value(v), ctx);
         fold_state_t left = get_fold_state(vlog_left(v), ctx);
         fold_state_t right = get_fold_state(vlog_right(v), ctx);
         fold_state_t state = MAX(value, MAX(left, right));
         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_INSIDE:
      {
         fold_state_t state = get_fold_state(vlog_value(v), ctx);
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            state = MAX(state, get_fold_state(vlog_param(v, i), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   case V_VALUE_RANGE:
      {
         vlog_node_t bounds[] = { vlog_left(v), vlog_right(v) };
         fold_state_t state = FOLD_CONST;
         for (int i = 0; i < ARRAY_LEN(bounds); i++) {
            if (vlog_kind(bounds[i]) != V_EMPTY)
               state = MAX(state, get_fold_state(bounds[i], ctx));
         }

         return state;
      }
   case V_CONCAT:
   case V_STREAM:
      {
         fold_state_t state = FOLD_CONST;
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            state = MAX(state, get_fold_state(vlog_param(v, i), ctx));

         if (vlog_has_value(v))
            state = MAX(state, get_fold_state(vlog_value(v), ctx));

         return state == FOLD_CONST ? FOLD_POSSIBLE : state;
      }
   default:
      ctx->nonconst = NULL;
      return FOLD_NON_CONST;
   }
}

static void *fold_make_node_cb(jit_scalar_t *result, void *arg)
{
   mir_unit_t *mu = arg;

   mir_type_t type = mir_get_result(mu);

   if (mir_is_string(mu, type)) {
      size_t len;
      const char *str = vstring_get(result[0].integer, &len);

      vlog_node_t v = vlog_new(V_STRING);
      vlog_set_number(v, number_from_string(str, len));
      return v;
   }

   switch (mir_get_class(mu, type)) {
   case MIR_TYPE_VEC2:
   case MIR_TYPE_VEC4:
      {
         const int size = mir_get_size(mu, type);
         const bool issigned = mir_get_signed(mu, type);

         const jit_scalar_t zero = { .integer = 0 };
         const bool is_vec2 = mir_get_class(mu, type) == MIR_TYPE_VEC2;

         number_t n = number_from_jit(size, issigned, result[0],
                                      is_vec2 ? zero : result[1]);

         vlog_node_t v = vlog_new(V_NUMBER);
         vlog_set_number(v, n);
         return v;
      }
   case MIR_TYPE_REAL:
      {
         vlog_node_t v = vlog_new(V_REAL);
         vlog_set_dval(v, result[0].real);
         return v;
      }
   default:
      return NULL;  // TODO
   }
}

static vlog_node_t fold_call_thunk(vlog_node_t v, fold_ctx_t *ctx)
{
   mir_unit_t *mu = vlog_lower_thunk(ctx->mir, NULL, v);

   vlog_node_t result = jit_call_thunk2(ctx->jit, mu, NULL,
                                        fold_make_node_cb, mu);

   mir_unit_free(mu);
   return result;
}

static void fold_report_non_const(vlog_node_t v, fold_ctx_t *ctx)
{
   if (ctx->nonconst == NULL)
      error_at(vlog_loc(v), "expression is not a constant");
   else {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "cannot ");
      switch (vlog_kind(ctx->nonconst)) {
      case V_FUNC_DECL:
         diag_printf(d, "call non-constant user function");
         break;
      case V_SYS_FCALL:
         diag_printf(d, "call system function");
         break;
      case V_VAR_DECL:
         diag_printf(d, "reference variable");
         break;
      case V_NET_DECL:
         diag_printf(d, "reference net");
         break;
      default:
         diag_printf(d, "reference");
         break;
      }
      diag_printf(d, " %pQ in constant expression",
                  vlog_ident(ctx->nonconst));

      if (vlog_kind(ctx->nonconst) != V_SYS_FCALL)
         diag_hint(d, vlog_loc(ctx->nonconst), "%pQ declared here",
                   vlog_ident(ctx->nonconst));

      diag_emit(d);
   }
}

static vlog_node_t fold_const_expr(vlog_node_t v, fold_ctx_t *ctx)
{
   switch (get_fold_state(v, ctx)) {
   case FOLD_CONST:
      return v;
   case FOLD_POSSIBLE:
      return fold_call_thunk(v, ctx);
   case FOLD_LATER:
      return NULL;
   case FOLD_NON_CONST:
      fold_report_non_const(v, ctx);
      return NULL;
   default:
      should_not_reach_here();
   }
}

static bool needs_conversion(vlog_node_t v)
{
   // True if the value of a parameter is a number that is changed by the
   // conversion to the type of the parameter

   vlog_node_t value = vlog_value(v), dt = vlog_type(v);
   if (vlog_kind(value) != V_NUMBER)
      return false;

   number_t n = vlog_number(value);
   if (is_implicit_data_type(dt) && vlog_ranges(dt) == 0)
      return number_is_fill(n);

   while (vlog_kind(dt) == V_TYPE_DECL)
      dt = vlog_type(dt);

   if (vlog_kind(dt) != V_DATA_TYPE)
      return number_is_fill(n);

   switch (vlog_subkind(dt)) {
   case DT_LOGIC:
   case DT_IMPLICIT:
   case DT_INTEGER:
   case DT_TIME:
   case DT_BIT:
   case DT_INT:
   case DT_SHORTINT:
   case DT_LONGINT:
   case DT_BYTE:
      {
         const unsigned width = vlog_size(dt);
         return width > 0
            && (number_is_fill(n) || number_width(n) != width
                || number_signed(n) != vlog_is_signed(dt));
      }
   default:
      return false;
   }
}

static bool is_flat_array(vlog_node_t v)
{
   // True if the value was replaced by fold_array_param

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) != V_CONCAT || vlog_has_value(value))
      return false;

   const int nparams = vlog_params(value);
   if (nparams != vlog_size(v))
      return false;

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(value, i);
      switch (vlog_kind(p)) {
      case V_REAL:
         break;
      case V_STRING:
         if (!vlog_is_string(vlog_type(v)))
            return false;
         break;
      case V_NUMBER:
         if (number_is_fill(vlog_number(p))
             || number_width(vlog_number(p)) != vlog_size(vlog_type(v)))
            return false;
         break;
      default:
         return false;
      }
   }

   return true;
}

static vlog_node_t fold_whole_array(vlog_node_t v, fold_ctx_t *ctx,
                                    fold_state_t *state)
{
   // Return a list with the values of the elements of an expression which
   // is an unpacked array

   if (vlog_kind(v) == V_REF && vlog_kind(vlog_ref(v)) == V_LOCALPARAM) {
      vlog_node_t d = vlog_ref(v);
      if (is_flat_array(d)) {
         *state = FOLD_CONST;
         return vlog_value(d);
      }

      ctx->later++;
      *state = FOLD_LATER;
      return NULL;
   }

   *state = get_fold_state(v, ctx);
   if (*state == FOLD_NON_CONST)
      fold_report_non_const(v, ctx);

   if (*state == FOLD_NON_CONST || *state == FOLD_LATER)
      return NULL;

   *state = FOLD_NON_CONST;

   vlog_node_t type = vlog_value_type(v);
   const int ndims = vlog_unpacked_dims(v);
   unsigned nelems = 1;
   for (int i = 0; i < ndims; i++) {
      int64_t left, right;
      if (i == 0 && vlog_kind(v) == V_PART_SELECT) {
         // Some of the elements of an array
         if (!vlog_get_const(vlog_left(v), &left)
             || !vlog_get_const(vlog_right(v), &right)) {
            *state = FOLD_LATER;
            return NULL;
         }

         nelems *= vlog_subkind(v) == V_RANGE_CONST
            ? llabs(left - right) + 1 : right;
      }
      else
         nelems *= vlog_size(vlog_range(type, i));
   }

   vlog_node_t bits = fold_call_thunk(v, ctx);
   if (bits == NULL)
      return NULL;
   else if (vlog_kind(bits) != V_NUMBER || nelems == 0
            || number_width(vlog_number(bits)) % nelems != 0) {
      error_at(vlog_loc(v), "sorry, an array of this type cannot be the value "
               "of a parameter");
      return NULL;
   }

   number_t n = vlog_number(bits);
   const unsigned size = number_width(n) / nelems;
   const unsigned nwords = (size + 63) / 64;

   uint64_t *awords LOCAL = xcalloc_array(nwords, sizeof(uint64_t));
   uint64_t *bwords LOCAL = xcalloc_array(nwords, sizeof(uint64_t));

   vlog_node_t list = vlog_new(V_CONCAT);
   vlog_set_loc(list, vlog_loc(v));

   for (int i = 0; i < nelems; i++) {
      // The first element is at the left
      const unsigned right = (nelems - 1 - i) * size;

      memset(awords, '\0', nwords * sizeof(uint64_t));
      memset(bwords, '\0', nwords * sizeof(uint64_t));

      for (int j = 0; j < size; j++) {
         const vlog_logic_t bit = number_bit(n, right + j);
         awords[j / 64] |= (uint64_t)(bit & 1) << (j % 64);
         bwords[j / 64] |= (uint64_t)(bit >> 1) << (j % 64);
      }

      jit_scalar_t abits, bbits;
      if (size > 64) {
         abits.pointer = awords;
         bbits.pointer = bwords;
      }
      else {
         abits.integer = awords[0];
         bbits.integer = bwords[0];
      }

      vlog_node_t elem = vlog_new(V_NUMBER);
      vlog_set_loc(elem, vlog_loc(v));
      vlog_set_number(elem, number_from_jit(size, vlog_is_signed(v), abits,
                                            bbits));

      vlog_add_param(list, elem);
   }

   *state = FOLD_CONST;
   return list;
}

static fold_state_t fold_array_element(vlog_node_t v, vlog_node_t p,
                                       vlog_node_t flat, fold_ctx_t *ctx)
{
   vlog_node_t elem = vlog_new(V_LOCALPARAM);
   vlog_set_loc(elem, vlog_loc(p));
   vlog_set_ident(elem, vlog_ident(v));
   vlog_set_type(elem, vlog_type(v));
   vlog_set_value(elem, p);

   const fold_state_t state = get_fold_state(p, ctx);
   if (state == FOLD_NON_CONST) {
      fold_report_non_const(elem, ctx);
      return state;
   }
   else if (state == FOLD_LATER)
      return state;
   else if (state == FOLD_POSSIBLE || needs_conversion(elem)
            || vlog_kind(p) == V_REF) {
      if ((p = fold_call_thunk(elem, ctx)) == NULL)
         return FOLD_NON_CONST;
   }

   vlog_add_param(flat, p);
   return FOLD_CONST;
}

static bool is_position(vlog_node_t item)
{
   return vlog_has_left(item) && vlog_kind(vlog_left(item)) == V_EMPTY;
}

static vlog_node_t fold_other_elements(vlog_node_t v, vlog_node_t value,
                                       vlog_node_t def, int *next,
                                       unsigned *repeat)
{
   // Value of the elements without an index in an assignment pattern: this
   // is given by a type key or the default item and is also that of each
   // element of a nested array

   const int nranges = vlog_ranges(v), first = *next;
   unsigned count = 1;

   if (vlog_kind(value) != V_PATTERN_EXPR)
      return def;

   const bool type_keys = vlog_has_type_keys(value);

   for (int i = first; type_keys && i <= nranges; i++) {
      vlog_node_t item = vlog_find_type_key(value, v, i);
      if (item != NULL) {
         *next = i;
         *repeat = count;
         return vlog_right(item);
      }

      if (i < nranges)
         count *= vlog_size(vlog_range(v, i));
   }

   if (def != NULL && (vlog_kind(def) == V_PATTERN_EXPR || vlog_is_array(def)))
      return def;

   vlog_node_t elem = vlog_value_type(vlog_type(v));
   if (elem != NULL && vlog_kind(elem) == V_STRUCT_DECL
       && (type_keys || def != NULL)
       && (def == NULL || !vlog_type_match(elem, def))) {
      // Apply the type keys and the default value to each member
      vlog_node_t new = vlog_new(V_PATTERN_EXPR);
      vlog_set_loc(new, vlog_loc(value));
      vlog_set_type(new, elem);

      const int nparams = vlog_params(value);
      for (int i = 0; i < nparams; i++) {
         vlog_node_t item = vlog_param(value, i);
         if (!vlog_has_left(item) || is_data_type(vlog_left(item)))
            vlog_add_param(new, item);
      }

      def = new;
   }

   if (def != NULL) {
      for (int i = first; i < nranges; i++)
         *repeat *= vlog_size(vlog_range(v, i));

      *next = nranges;
   }

   return def;
}

static fold_state_t fold_array_elements(vlog_node_t v, vlog_node_t value,
                                        int dim, vlog_node_t flat,
                                        fold_ctx_t *ctx);

static bool is_array_item(vlog_node_t v, vlog_node_t item, int dim)
{
   // True if the item of an unpacked array concatenation is an array with
   // elements for this dimension of the parameter

   return vlog_kind(item) != V_PATTERN_EXPR && vlog_is_array(item)
      && vlog_unpacked_dims(item) >= vlog_ranges(v) - dim;
}

static fold_state_t fold_array_concat(vlog_node_t v, vlog_node_t value,
                                      int dim, vlog_node_t flat,
                                      fold_ctx_t *ctx)
{
   // Some of the items are arrays, see 1800-2023 section 10.10

   unsigned inner = 1, count = 0;
   const int nranges = vlog_ranges(v);
   for (int i = dim + 1; i < nranges; i++)
      inner *= vlog_size(vlog_range(v, i));

   const int nparams = vlog_params(value);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(value, i);
      if (vlog_kind(value) == V_PATTERN_EXPR)
         p = vlog_right(p);

      if (!is_array_item(v, p, dim)) {
         const fold_state_t state =
            fold_array_elements(v, p, dim + 1, flat, ctx);
         if (state != FOLD_CONST)
            return state;

         count++;
         continue;
      }

      fold_state_t state;
      vlog_node_t list = fold_whole_array(p, ctx, &state);
      if (list == NULL)
         return state;

      const int nlist = vlog_params(list);
      for (int j = 0; j < nlist; j++) {
         state = fold_array_element(v, vlog_param(list, j), flat, ctx);
         if (state != FOLD_CONST)
            return state;
      }

      count += nlist / inner;
   }

   const unsigned nelems = vlog_size(vlog_range(v, dim));
   if (count != nelems) {
      error_at(vlog_loc(value), "expected %u elements for array parameter "
               "%pQ but have %u", nelems, vlog_ident(v), count);
      return FOLD_NON_CONST;
   }

   return FOLD_CONST;
}

static fold_state_t fold_array_elements(vlog_node_t v, vlog_node_t value,
                                        int dim, vlog_node_t flat,
                                        fold_ctx_t *ctx)
{
   // Append the elements of an array parameter to a list in which each one
   // is a constant with the type of the element

   if (dim == vlog_ranges(v))
      return fold_array_element(v, value, flat, ctx);

   const vlog_kind_t kind = vlog_kind(value);

   if (kind != V_PATTERN_EXPR && vlog_is_array(value)) {
      fold_state_t state;
      vlog_node_t list = fold_whole_array(value, ctx, &state);
      if (list == NULL)
         return state;

      unsigned total = 1;
      const int nranges = vlog_ranges(v);
      for (int i = dim; i < nranges; i++)
         total *= vlog_size(vlog_range(v, i));

      const int nparams = vlog_params(list);
      if (nparams != total) {
         error_at(vlog_loc(value), "expected %u elements for array parameter "
                  "%pQ but have %d", total, vlog_ident(v), nparams);
         return FOLD_NON_CONST;
      }

      for (int i = 0; i < nparams; i++) {
         state = fold_array_element(v, vlog_param(list, i), flat, ctx);
         if (state != FOLD_CONST)
            return state;
      }

      return FOLD_CONST;
   }
   else if (kind != V_PATTERN_EXPR
            && (kind != V_CONCAT || vlog_has_value(value))) {
      if (dim > 0)   // Otherwise reported by vlog_check
         error_at(vlog_loc(value), "the value of array parameter %pQ must be "
                  "an assignment pattern or an array", vlog_ident(v));
      return FOLD_NON_CONST;
   }

   vlog_node_t range = vlog_range(v, dim);
   const unsigned nelems = vlog_size(range);
   const int nparams = vlog_params(value);

   for (int i = 0; !vlog_has_value(value) && i < nparams; i++) {
      vlog_node_t p = vlog_param(value, i);
      if (kind == V_PATTERN_EXPR) {
         if (!is_position(p))
            break;

         p = vlog_right(p);
      }

      if (is_array_item(v, p, dim))
         return fold_array_concat(v, value, dim, flat, ctx);
   }

   vlog_node_t *elems LOCAL = xcalloc_array(nelems + 1, sizeof(vlog_node_t));
   vlog_node_t def = NULL;

   int64_t left, right, count = nparams;
   if (!vlog_bounds(range, &left, &right))
      return FOLD_LATER;

   if (vlog_has_value(value)) {
      vlog_node_t repeat = fold_const_expr(vlog_value(value), ctx);
      if (repeat == NULL || !vlog_get_const(repeat, &count))
         return FOLD_LATER;

      count *= nparams;
   }

   if (kind == V_CONCAT || is_position(vlog_param(value, 0))) {
      if (count != nelems) {
         error_at(vlog_loc(value), "expected %u elements for array parameter "
                  "%pQ but have %"PRIi64, nelems, vlog_ident(v), count);
         return FOLD_NON_CONST;
      }

      for (int i = 0; i < nelems; i++) {
         vlog_node_t p = vlog_param(value, i % nparams);
         elems[i] = kind == V_CONCAT ? p : vlog_right(p);
      }
   }
   else {
      for (int i = 0; i < nparams; i++) {
         vlog_node_t item = vlog_param(value, i);
         if (!vlog_has_left(item)) {
            def = vlog_right(item);
            continue;
         }
         else if (is_data_type(vlog_left(item))) {
            if (get_size_state(vlog_left(item), ctx) != FOLD_CONST)
               return FOLD_LATER;

            continue;
         }

         vlog_node_t key = fold_const_expr(vlog_left(item), ctx);

         int64_t index;
         if (key == NULL || !vlog_get_const(key, &index))
            return FOLD_LATER;
         else if (index < MIN(left, right) || index > MAX(left, right)) {
            error_at(vlog_loc(item), "index %"PRIi64" outside of %pQ range "
                     "%"PRIi64":%"PRIi64, index, vlog_ident(v), left, right);
            return FOLD_NON_CONST;
         }

         elems[llabs(index - left)] = vlog_right(item);
      }
   }

   int next = dim + 1;
   unsigned repeat = 1;
   vlog_node_t other =
      fold_other_elements(v, value, def, &next, &repeat);

   for (int i = 0; i < nelems; i++) {
      vlog_node_t p = elems[i] ?: other;
      if (p == NULL) {
         error_at(vlog_loc(value), "missing value for the element of array "
                  "parameter %pQ with index %"PRIi64, vlog_ident(v),
                  left < right ? left + i : left - i);
         return FOLD_NON_CONST;
      }

      const bool explicit = elems[i] != NULL;
      for (int j = 0; j < (explicit ? 1 : repeat); j++) {
         const fold_state_t state =
            fold_array_elements(v, p, explicit ? dim + 1 : next, flat, ctx);
         if (state != FOLD_CONST)
            return state;
      }
   }

   return FOLD_CONST;
}

static vlog_node_t fold_array_param(vlog_node_t v, fold_ctx_t *ctx)
{
   vlog_node_t value = vlog_value(v);
   if (is_implicit_data_type(vlog_type(v))
            && vlog_ranges(vlog_type(v)) == 0)
      return v;   // Only constant selects are supported

   // The bounds of the array must be known
   fold_state_t state = get_size_state(vlog_type(v), ctx);
   const int nranges = vlog_ranges(v);
   for (int i = 0; i < nranges; i++) {
      vlog_node_t r = vlog_range(v, i);
      if (vlog_subkind(r) != V_DIM_UNPACKED)
         return v;

      state = MAX(state, get_size_state(r, ctx));
   }

   if (state != FOLD_CONST || is_flat_array(v))
      return v;

   vlog_node_t flat = vlog_new(V_CONCAT);
   vlog_set_loc(flat, vlog_loc(value));

   if (fold_array_elements(v, value, 0, flat, ctx) == FOLD_CONST)
      vlog_set_value(v, flat);

   return v;
}

static vlog_node_t fold_localparam(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_ranges(v) > 0)
      return fold_array_param(v, ctx);

   vlog_node_t value = vlog_value(v);
   fold_state_t state = get_fold_state(value, ctx);
   if (state != FOLD_NON_CONST)
      state = MAX(state, get_type_state(vlog_type(v), ctx));

   if (state == FOLD_CONST && needs_conversion(v))
      state = FOLD_POSSIBLE;

   switch (state) {
   case FOLD_CONST:
      break;
   case FOLD_POSSIBLE:
      {
         vlog_node_t result = fold_call_thunk(v, ctx);
         if (result == NULL)
            return v;

         vlog_set_value(v, (value = result));
      }
      break;
   case FOLD_LATER:
      return v;
   case FOLD_NON_CONST:
      fold_report_non_const(value, ctx);
      return v;
   }

   vlog_node_t vtype = vlog_type(v);
   if (!is_implicit_data_type(vtype) || vlog_ranges(vtype) > 0)
      return v;

   vlog_node_t dt = vlog_new(V_DATA_TYPE);
   vlog_set_loc(dt, vlog_loc(v));

   if (vlog_kind(value) == V_NUMBER && !vlog_is_signed(value)
       && (vlog_flags(vtype) & VLOG_F_SIGNED)) {
      // The value is converted to signed with the same width, see
      // 1800-2023 section 6.20.2
      number_t n = vlog_number(value);
      const unsigned nbits = number_width(n);

      const uint64_t *abits, *bbits;
      number_get(n, &abits, &bbits);

      jit_scalar_t a, b;
      if (nbits <= 64) {
         a.integer = abits[0];
         b.integer = bbits[0];
      }
      else {
         a.pointer = (void *)abits;
         b.pointer = (void *)bbits;
      }

      vlog_node_t conv = vlog_new(V_NUMBER);
      vlog_set_loc(conv, vlog_loc(value));
      vlog_set_number(conv, number_from_jit(nbits, true, a, b));

      vlog_set_value(v, (value = conv));
   }

   int width = 32;
   bool issigned = true;
   const vlog_kind_t kind = vlog_kind(value);
   if (kind == V_REAL)
      vlog_set_subkind(dt, DT_REAL);
   else {
      width = vlog_width(value);
      issigned = vlog_is_signed(value);

      if (width == 32 && issigned) {
         vlog_set_subkind(dt, DT_INTEGER);
         vlog_set_flags(dt, VLOG_F_SIGNED);
      }
      else {
         vlog_set_subkind(dt, DT_LOGIC);
         if (issigned)
            vlog_set_flags(dt, VLOG_F_SIGNED);
         else if (kind == V_STRING)
            vlog_set_flags(dt, VLOG_F_FOLDED);   // See vpi_is_string
      }
   }

   if (width != 1 && kind != V_REAL) {
      vlog_node_t left = vlog_new(V_NUMBER);
      vlog_set_number(left, number_from_int(width - 1));

      vlog_node_t right = vlog_new(V_NUMBER);
      vlog_set_number(right, number_from_int(0));

      vlog_node_t r = vlog_new(V_DIMENSION);
      vlog_set_subkind(r, V_DIM_PACKED);
      vlog_set_left(r, left);
      vlog_set_right(r, right);

      vlog_add_range(dt, r);
   }

   vlog_set_type(v, dt);
   return v;
}

static bool is_unknown_number(vlog_node_t v)
{
   if (vlog_kind(v) == V_REF && vlog_has_ref(v)) {
      vlog_node_t d = vlog_ref(v);
      if ((vlog_kind(d) != V_LOCALPARAM && vlog_kind(d) != V_PARAM_DECL)
          || !vlog_has_value(d))
         return false;

      v = vlog_value(d);
   }

   return vlog_kind(v) == V_NUMBER && !number_is_defined(vlog_number(v));
}

static void check_bound(vlog_node_t v)
{
   // An unsigned parameter with value zero in [N-1:0].  The bound is taken
   // as -1 which is also what an integer parameter gives.

   if (vlog_kind(v) != V_NUMBER)
      return;

   number_t n = vlog_number(v);
   if (number_width(n) == 32 && !number_signed(n) && number_is_defined(n)
       && number_bit(n, 31) == LOGIC_1 && !vlog_seen_before(v))
      strict_at(vlog_loc(v), "the bound %u of the range is taken as %d",
                (uint32_t)number_integer(n), (int32_t)number_integer(n));
}

static vlog_node_t fold_dimension(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_is_dynamic_dim(v) && !vlog_has_left(v))
      return v;

   vlog_node_t left = fold_const_expr(vlog_left(v), ctx);
   if (left != NULL) {
      vlog_set_left(v, left);
      check_bound(left);
   }

   vlog_node_t right = fold_const_expr(vlog_right(v), ctx);
   if (right != NULL)
      vlog_set_right(v, right);

   if ((left != NULL && is_unknown_number(left))
       || (right != NULL && is_unknown_number(right)))
      error_at(vlog_loc(v), "the bounds of a range cannot have unknown bits");

   int64_t size;
   if (vlog_subkind(v) == V_DIM_SIZE && right != NULL
       && vlog_get_const(right, &size)) {
      // Convert [N] to [0:N-1]
      if (size <= 0) {
         error_at(vlog_loc(v), "size of array dimension must be positive "
                  "but is %"PRIi64, size);
         size = 1;
      }

      vlog_node_t last = vlog_new(V_NUMBER);
      vlog_set_loc(last, vlog_loc(v));
      vlog_set_number(last, number_from_int(size - 1));

      vlog_set_right(v, last);
      vlog_set_subkind(v, V_DIM_UNPACKED);
   }

   return v;
}

static vlog_node_t fold_param_decl(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_has_value(v)) {
      const int nranges = vlog_ranges(v);
      for (int i = 0; i < nranges; i++) {
         if (get_size_state(vlog_range(v, i), ctx) != FOLD_CONST)
            return v;   // Depends on another parameter
      }

      vlog_node_t value = vlog_value(v);
      if (get_fold_state(value, ctx) == FOLD_NON_CONST)
         fold_report_non_const(value, ctx);
   }

   return v;
}

static vlog_node_t fold_enum_decl(vlog_node_t v, fold_ctx_t *ctx)
{
   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t di = vlog_decl(v, i);
      assert(vlog_has_value(di));

      vlog_node_t value = vlog_value(di);
      if (vlog_kind(value) != V_NUMBER)
         continue;

      number_t n = vlog_number(value);

      for (int j = 0; j < i; j++) {
         vlog_node_t dj = vlog_decl(v, j), cmp = vlog_value(dj);
         if (vlog_kind(cmp) != V_NUMBER)
            continue;
         else if (number_equal(vlog_number(cmp), n)) {
            error_at(vlog_loc(di), "enum names %pQ and %pQ both have "
                     "value %"PRIi64, vlog_ident(dj), vlog_ident(di),
                     number_integer(n));
            return v;
         }
      }
   }

   return v;
}

static vlog_node_t fold_part_select(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_is_dynamic(vlog_value(v)))
      return v;   // The bounds of a slice of a queue can be variables

   if (vlog_subkind(v) == V_RANGE_CONST) {
      vlog_node_t left = fold_const_expr(vlog_left(v), ctx);
      if (left != NULL)
         vlog_set_left(v, left);
   }

   vlog_node_t right = fold_const_expr(vlog_right(v), ctx);
   if (right != NULL)
      vlog_set_right(v, right);

   if (vlog_subkind(v) != V_RANGE_CONST
       && vlog_kind(vlog_right(v)) == V_NUMBER) {
      number_t n = vlog_number(vlog_right(v));
      if (!number_is_defined(n) || number_integer(n) <= 0)
         rule_at(vlog_loc(vlog_right(v)), "the width of a part select should "
                 "be positive");
   }

   return v;
}

static vlog_node_t fold_concat(vlog_node_t v, fold_ctx_t *ctx)
{
   // The number of copies of a string can be a variable, see 1800-2023
   // section 11.4.12.2

   if (vlog_has_value(v)) {
      const bool is_string = vlog_is_string(v) || vlog_is_literal_concat(v);
      if (is_string && get_fold_state(vlog_value(v), ctx) == FOLD_NON_CONST)
         return v;
   }

   return fold_const_value(v, ctx);
}

static vlog_node_t fold_const_value(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_has_value(v) && !is_data_type(vlog_value(v))) {
      vlog_node_t value = fold_const_expr(vlog_value(v), ctx);
      if (value != NULL)
         vlog_set_value(v, value);
   }

   return v;
}

static bool fold_param_concat(vlog_node_t v, fold_ctx_t *ctx)
{
   // The items are the elements if the parameter is an unpacked array but
   // this is not known here

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) != V_CONCAT || vlog_has_value(value)
       || vlog_is_dynamic(value))
      return false;

   bool done = true;
   const int nparams = vlog_params(value);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(value, i);
      if (vlog_is_array(p) || vlog_is_string(p) || vlog_kind(p) == V_STRING)
         return false;

      done &= vlog_kind(p) == V_NUMBER;
   }

   if (done)
      return true;

   vlog_node_t new = vlog_new(V_CONCAT);
   vlog_set_loc(new, vlog_loc(value));

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = fold_const_expr(vlog_param(value, i), ctx);
      if (p == NULL)
         return true;

      vlog_add_param(new, p);
   }

   vlog_set_value(v, new);
   return true;
}

static vlog_node_t fold_param_value(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_has_value(v) && !is_data_type(vlog_value(v))) {
      if (!vlog_has_ident(v) && !vlog_is_array(vlog_value(v))
          && get_fold_state(vlog_value(v), ctx) == FOLD_NON_CONST)
         return v;   // May be the delay of a primitive, otherwise reported
                     // when the module is elaborated

      if (fold_param_concat(v, ctx))
         return v;
   }

   if (!vlog_has_value(v) || is_data_type(vlog_value(v))
       || !vlog_is_array(vlog_value(v)))
      return fold_const_value(v, ctx);

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) == V_REF && vlog_kind(vlog_ref(value)) == V_LOCALPARAM)
      return v;

   fold_state_t state;
   vlog_node_t list = fold_whole_array(value, ctx, &state);
   if (list == NULL)
      return v;

   // Replace the expression by a reference to an array parameter with the
   // same type
   vlog_node_t type = vlog_value_type(value);
   const int ndims = vlog_unpacked_dims(value);

   vlog_node_t d = vlog_new(V_LOCALPARAM);
   vlog_set_loc(d, vlog_loc(value));
   vlog_set_ident(d, vlog_has_ident(v) ? vlog_ident(v) : ident_new("value"));

   vlog_set_type(d, vlog_split_array_type(type, ndims, d));
   vlog_set_value(d, list);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_loc(ref, vlog_loc(value));
   vlog_set_ident(ref, vlog_ident(d));
   vlog_set_ref(ref, d);

   vlog_set_value(v, ref);
   return v;
}

static vlog_node_t fold_cast(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_subkind(v) != V_CAST_WIDTH)
      return v;

   vlog_node_t width = fold_const_expr(vlog_left(v), ctx);
   if (width != NULL) {
      vlog_set_left(v, width);

      int64_t ival;
      if (!vlog_get_const(width, &ival) || ival <= 0)
         error_at(vlog_loc(vlog_left(v)), "the size of a cast must be a "
                  "positive integer");
   }

   return v;
}

static vlog_node_t object_type(vlog_node_t v)
{
   // The type of an object or an element of an array as it is written in
   // the declaration

   int nselects = 0;
   if (vlog_kind(v) == V_BIT_SELECT) {
      nselects = vlog_params(v);
      v = vlog_value(v);
   }

   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
      if (vlog_has_ref(v))
         break;
      // Fall-through
   default:
      return NULL;
   }

   vlog_node_t decl = vlog_ref(v);
   switch (vlog_kind(decl)) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_LOCAL_DECL:
      break;
   default:
      return NULL;
   }

   if (!vlog_has_type(decl))
      return NULL;

   const int nranges = vlog_ranges(decl);
   if (nselects > nranges || vlog_unpacked_dims(decl) != nranges)
      return NULL;

   vlog_node_t type = vlog_type(decl);
   while (vlog_has_unpacked_dims(type))
      type = vlog_type(type);   // Dimensions were added to the object

   if (nselects == nranges)
      return type;

   vlog_node_t d = vlog_new(V_TYPE_DECL);
   vlog_set_loc(d, vlog_loc(v));
   vlog_set_ident(d, ident_new("type"));
   vlog_set_type(d, type);

   for (int i = nselects; i < nranges; i++)
      vlog_add_range(d, vlog_range(decl, i));

   return d;
}

static vlog_node_t fold_typename(vlog_node_t v, fold_ctx_t *ctx)
{
   vlog_node_t type = vlog_param(v, 0);
   if (!is_data_type(type)) {
      // The size of an expression is not evaluated yet
      vlog_node_t obj = object_type(type);
      if (obj == NULL && vlog_width(type) == 1 && !vlog_is_real(type)
          && !vlog_is_string(type) && vlog_kind(type) == V_BIT_SELECT) {
         // One bit of a vector
         vlog_node_t bit = vlog_type_of(type);
         obj = vlog_new(V_DATA_TYPE);
         vlog_set_loc(obj, vlog_loc(type));
         vlog_set_subkind(obj, vlog_subkind(bit));
      }

      type = vlog_rewrite(obj ?: vlog_type_of(type), NULL, vlog_fold_post_cb,
                          ctx);
   }

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_type_name(type, tb);

   vlog_node_t s = vlog_new(V_STRING);
   vlog_set_loc(s, vlog_loc(v));
   vlog_set_number(s, number_from_string(tb_get(tb), tb_len(tb)));
   return s;
}

static vlog_node_t fold_sformatf(vlog_node_t v, fold_ctx_t *ctx)
{
   const int nparams = vlog_params(v);
   for (int i = 1; i < nparams; i++) {
      const fold_state_t state = get_fold_state(vlog_param(v, i), ctx);
      if (state != FOLD_CONST && state != FOLD_POSSIBLE)
         return v;
   }

   LOCAL_TEXT_BUF tb = tb_new();
   if (!format_message(tb, v, 1, ctx))
      return v;

   // A literal argument of a task such as $display is a format string
   if (strchr(tb_get(tb), '%') != NULL)
      return v;

   vlog_node_t s = vlog_new(V_STRING);
   vlog_set_loc(s, vlog_loc(v));
   vlog_set_number(s, number_from_string(tb_get(tb), tb_len(tb)));
   return s;
}

static vlog_node_t fold_sys_fcall(vlog_node_t v, fold_ctx_t *ctx)
{
   if (is_simple_sformatf(v))
      return fold_sformatf(v, ctx);
   else if (!vlog_is_type_query(vlog_subkind(v)))
      return v;

   int64_t result;
   if (get_query_state(v, ctx) != FOLD_CONST)
      return v;
   else if (vlog_subkind(v) == V_SYSTF_TYPENAME)
      return fold_typename(v, ctx);

   if (!vlog_type_query(v, &result))
      return v;

   vlog_node_t n = vlog_new(V_NUMBER);
   vlog_set_loc(n, vlog_loc(v));
   vlog_set_number(n, number_from_int(result));
   return n;
}

static vlog_node_t fold_if_generate(vlog_node_t v, fold_ctx_t *ctx)
{
   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);
      if (vlog_has_value(c)) {
         vlog_node_t value = fold_const_expr(vlog_value(c), ctx);
         if (value == NULL)
            return v;

         vlog_set_value(c, value);

         int64_t ival;
         if (!vlog_get_const(value, &ival) || ival == 0)
            continue;
      }

      return vlog_stmts(c) == 1 ? vlog_stmt(c, 0) : NULL;
   }

   return NULL;   // None of the conditions are true
}

static vlog_node_t fold_bit_select(vlog_node_t v, fold_ctx_t *ctx)
{
   // Replace a constant select of an unpacked array local parameter
   // with the expression for that element

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) != V_REF || !vlog_has_ref(value))
      return v;

   vlog_node_t decl = vlog_ref(value);
   const int nranges = vlog_kind(decl) == V_LOCALPARAM ? vlog_ranges(decl) : 0;
   if (nranges == 0 || vlog_params(v) != nranges)
      return v;

   vlog_node_t elems = vlog_value(decl);
   if (vlog_kind(elems) != V_CONCAT || vlog_has_value(elems))
      return v;

   int64_t pos = 0;
   for (int i = 0; i < nranges; i++) {
      vlog_node_t r = vlog_range(decl, i);
      vlog_node_t lnode = fold_const_expr(vlog_left(r), ctx);
      vlog_node_t rnode = fold_const_expr(vlog_right(r), ctx);

      ctx->nonconst = NULL;
      if (get_fold_state(vlog_param(v, i), ctx) == FOLD_NON_CONST)
         return v;   // Read from a table when the design runs

      vlog_node_t sel = fold_const_expr(vlog_param(v, i), ctx);

      int64_t left, right, index;
      if (lnode == NULL || !vlog_get_const(lnode, &left)
          || rnode == NULL || !vlog_get_const(rnode, &right)
          || sel == NULL || !vlog_get_const(sel, &index))
         return v;

      if (index < MIN(left, right) || index > MAX(left, right)) {
         error_at(vlog_loc(v), "index %"PRIi64" outside of %pQ range %"PRIi64
                  ":%"PRIi64, index, vlog_ident(decl), left, right);
         return v;
      }

      pos *= llabs(left - right) + 1;
      pos += llabs(index - left);
   }

   const bool is_flat = is_flat_array(decl);

   if (pos >= vlog_params(elems) || (nranges > 1 && !is_flat))
      return v;
   else if (is_flat && hset_contains(ctx->prefixes, v))
      return v;   // A number cannot be the prefix of another select

   vlog_node_t elem = vlog_param(elems, pos);
   if (!vlog_is_string(v) || vlog_is_string(elem))
      return elem;

   // A string literal does not have string type
   vlog_node_t cast = vlog_new(V_CAST);
   vlog_set_loc(cast, vlog_loc(v));
   vlog_set_subkind(cast, V_CAST_TYPE);
   vlog_set_type(cast, vlog_get_type(vlog_type(decl)));
   vlog_set_value(cast, elem);
   return cast;
}

static void fold_func_types_cb(vlog_node_t v, void *context)
{
   switch (vlog_kind(v)) {
   case V_FUNC_DECL:
   case V_TF_PORT_DECL:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_LOCALPARAM:
   case V_CAST:
      if (vlog_has_type(v))
         (void)get_type_state(vlog_type(v), context);
      break;
   default:
      break;
   }
}

typedef struct {
   fold_ctx_t *fold;
   hset_t     *seen;
} fold_callees_t;

static void fold_callee_cb(vlog_node_t v, void *context)
{
   fold_callees_t *cc = context;

   switch (vlog_kind(v)) {
   case V_REF:
      (void)get_fold_state(v, cc->fold);
      break;
   default:
      fold_func_types_cb(v, cc->fold);
      break;
   }
}

static void fold_call_cb(vlog_node_t v, void *context)
{
   // A function cannot be evaluated before all those which it calls

   fold_callees_t *cc = context;

   if (vlog_kind(v) != V_USER_FCALL || vlog_has_value(v) || !vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) != V_FUNC_DECL || hset_contains(cc->seen, d)
       || (vlog_flags(d) & VLOG_F_FOLDED))
      return;

   hset_insert(cc->seen, d);
   hset_insert(cc->fold->funcdeps, d);

   vlog_visit(d, fold_callee_cb, cc);
   vlog_visit(d, fold_call_cb, cc);
}

static vlog_node_t fold_func_decl(vlog_node_t v, fold_ctx_t *ctx)
{
   if (ctx->func != v)
      return v;   // Method of a class used by another function

   // The types may also depend on parameters which do not have a value yet
   if (ctx->later == 0)
      vlog_visit(v, fold_func_types_cb, ctx);

   if (ctx->later == 0) {
      fold_callees_t cc = {
         .fold = ctx,
         .seen = hset_new(4),
      };
      hset_insert(cc.seen, v);
      vlog_visit(v, fold_call_cb, &cc);
      hset_free(cc.seen);
   }

   ctx->func = NULL;

   if (ctx->later == 0) {
      vlog_set_flags(v, VLOG_F_FOLDED);
      ctx->retry |= hset_contains(ctx->funcdeps, v);
   }

   return v;
}

static vlog_node_t fold_ref(vlog_node_t v, fold_ctx_t *ctx)
{
   if (ctx->func != NULL) {
      // Do not evalulate constant functions which reference unbound or
      // unfolded parameters
      (void)get_fold_state(v, ctx);
   }

   return v;
}

static void find_type_query_cb(vlog_node_t v, void *context)
{
   bool *found = context;
   *found |= vlog_kind(v) == V_SYS_FCALL
      && vlog_is_type_query(vlog_subkind(v));
}

static bool copy_all_pred(vlog_node_t v, void *context)
{
   return true;
}

static void prune_if_generate(vlog_node_t v, fold_ctx_t *ctx)
{
   // Discard the branches that are not taken before their contents are
   // visited as these may not be valid with the current parameters.  The
   // branches themselves may be shared with other instances and must not
   // be modified.

   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);

      if (vlog_has_value(c)) {
         vlog_node_t value = vlog_value(c);

         bool query = false;
         vlog_visit(value, find_type_query_cb, &query);

         if (query) {
            // Evaluate the dimensions of the types first
            value = vlog_copy(value, copy_all_pred, NULL);
            value = vlog_rewrite(value, NULL, vlog_fold_post_cb, ctx);
         }

         switch (get_fold_state(value, ctx)) {
         case FOLD_CONST:
            break;
         case FOLD_POSSIBLE:
            value = fold_call_thunk(value, ctx);
            break;
         default:
            return;   // Try again after the condition is folded
         }

         int64_t ival;
         if (value == NULL)
            return;
         else if (!vlog_get_const(value, &ival) || ival == 0)
            continue;
      }

      vlog_trim_conds(v, i, 1);
      return;
   }

   vlog_trim_conds(v, 0, 0);   // None of the conditions are true
}

static void vlog_fold_pre_cb(vlog_node_t v, void *context)
{
   fold_ctx_t *ctx = context;

   switch (vlog_kind(v)) {
   case V_FUNC_DECL:
      if (ctx->func == NULL) {
         ctx->func = v;
         ctx->later = 0;
      }
      break;
   case V_IF_GENERATE:
      prune_if_generate(v, ctx);
      break;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
   case V_METHOD_CALL:
   case V_ARRAY_METHOD:
      if (vlog_kind(vlog_value(v)) == V_BIT_SELECT)
         hset_insert(ctx->prefixes, vlog_value(v));
      break;
   default:
      break;
   }
}

static vlog_node_t fold_property(vlog_node_t v, fold_ctx_t *ctx)
{
   // Bounds of a delay or repetition

   if (!vlog_has_left(v))
      return v;

   vlog_node_t left = fold_const_expr(vlog_left(v), ctx);
   if (left != NULL)
      vlog_set_left(v, left);

   if (vlog_has_value(v) && vlog_kind(vlog_value(v)) != V_EMPTY) {
      vlog_node_t value = fold_const_expr(vlog_value(v), ctx);
      if (value != NULL)
         vlog_set_value(v, value);
   }

   return v;
}

static vlog_node_t fold_sample(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_kind(vlog_param(v, 0)) != V_EMPTY) {
      vlog_node_t depth = fold_const_expr(vlog_param(v, 0), ctx);
      if (depth != NULL)
         vlog_set_param(v, 0, depth);
   }

   return v;
}

static vlog_node_t fold_pattern_item(vlog_node_t v, fold_ctx_t *ctx)
{
   // The key for an element of an array is a constant expression

   if (!vlog_has_left(v))
      return v;

   vlog_node_t key = vlog_left(v);
   switch (vlog_kind(key)) {
   case V_BINARY:
   case V_UNARY:
   case V_COND_EXPR:
   case V_CAST:
   case V_SYS_FCALL:
   case V_USER_FCALL:
      if (get_fold_state(key, ctx) == FOLD_POSSIBLE) {
         vlog_node_t value = fold_call_thunk(key, ctx);
         if (value != NULL)
            vlog_set_left(v, value);
      }
      break;
   default:
      break;
   }

   return v;
}

static vlog_node_t vlog_fold_post_cb(vlog_node_t v, void *context)
{
   switch (vlog_kind(v)) {
   case V_LOCALPARAM:
      return fold_localparam(v, context);
   case V_PARAM_DECL:
      return fold_param_decl(v, context);
   case V_ENUM_DECL:
      return fold_enum_decl(v, context);
   case V_DIMENSION:
      return fold_dimension(v, context);
   case V_PART_SELECT:
      return fold_part_select(v, context);
   case V_BIT_SELECT:
      return fold_bit_select(v, context);
   case V_CONCAT:
      return fold_concat(v, context);
   case V_STREAM:
   case V_ENUM_NAME:
      return fold_const_value(v, context);
   case V_PARAM_ASSIGN:
      return fold_param_value(v, context);
   case V_DEFPARAM:
      if (vlog_is_array(vlog_value(v)))
         return v;   // Evaluated when the parameter is folded
      return fold_const_value(v, context);
   case V_MIN_TYP_MAX:
      if (((fold_ctx_t *)context)->analysis)
         return v;

      switch (opt_get_int(OPT_DELAYS)) {
      case DELAYS_MIN: return vlog_left(v);
      case DELAYS_MAX: return vlog_right(v);
      default: return vlog_value(v);
      }
   case V_CAST:
      return fold_cast(v, context);
   case V_SYS_FCALL:
      return fold_sys_fcall(v, context);
   case V_IF_GENERATE:
      return fold_if_generate(v, context);
   case V_FUNC_DECL:
      return fold_func_decl(v, context);
   case V_REF:
      return fold_ref(v, context);
   case V_PROPERTY:
      return fold_property(v, context);
   case V_PATTERN_ITEM:
      return fold_pattern_item(v, context);
   case V_SAMPLE:
      return fold_sample(v, context);
   default:
      return v;
   }
}

bool vlog_seen_before(vlog_node_t v)
{
   // The same source is visited in many instances

   static hash_t *seen = NULL;
   if (seen == NULL)
      seen = hash_new(64);

   const loc_t *loc = vlog_loc(v);
   const uintptr_t key = ((uintptr_t)loc->file_ref << 48)
      ^ ((uintptr_t)loc->first_line << 16) ^ ((uintptr_t)loc->first_column << 1)
      ^ 1;
   if (hash_get(seen, (void *)key) != NULL)
      return true;

   hash_put(seen, (void *)key, seen);
   return false;
}

typedef struct {
   hset_t *operands;   // Concatenations inside another one
   hset_t *guarded;
} replication_ctx_t;

static bool is_implicit_const(vlog_node_t decl)
{
   switch (vlog_kind(decl)) {
   case V_PARAM_DECL:
   case V_LOCALPARAM:
   case V_ENUM_NAME:
   case V_GENVAR_DECL:
      return true;
   default:
      return false;
   }
}

static void find_operands_cb(vlog_node_t v, void *context)
{
   hset_t *operands = context;

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) == V_CONCAT)
         hset_insert(operands, p);
   }
}

static void find_variable_cb(vlog_node_t v, void *context)
{
   bool *found = context;
   *found |= !vlog_has_ref(v) || !is_implicit_const(vlog_ref(v));
}

static void mark_concat_cb(vlog_node_t v, void *context)
{
   hset_insert((hset_t *)context, v);
}

static void find_const_condition_cb(vlog_node_t v, void *context)
{
   // The branches of a condition which depends only on parameters often
   // contain a count that is valid only in the branch which is selected

   if (!vlog_has_value(v))
      return;

   bool found = false;
   vlog_visit_only(vlog_value(v), find_variable_cb, &found, V_REF);
   if (!found)
      vlog_visit_only(v, mark_concat_cb, context, V_CONCAT);
}

static void check_replication_cb(vlog_node_t v, void *context)
{
   // A count of zero is allowed only for an operand of a concatenation
   // which has another one with a positive size, see 1800-2023 section
   // 11.4.12.1

   const replication_ctx_t *ctx = context;
   if (hset_contains(ctx->guarded, v))
      return;

   int64_t count;
   if (vlog_has_value(v) && vlog_get_const(vlog_value(v), &count)) {
      if (count < 0 && !vlog_seen_before(v))
         rule_at(vlog_loc(v), "the replication count %"PRIi64" is negative and "
                 "gives an empty value", count);
      else if (count == 0 && !hset_contains(ctx->operands, v) && !vlog_seen_before(v))
         rule_at(vlog_loc(v), "a replication count of zero gives an empty "
                 "value");
      else if (count <= 0)
         return;
   }

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) != V_CONCAT || !vlog_has_value(p)
          || !vlog_get_const(vlog_value(p), &count) || count != 0)
         return;
   }

   if (nparams > 0 && !vlog_seen_before(v))
      rule_at(vlog_loc(v), "all operands of the concatenation have a "
              "replication count of zero");
}

static void check_enum_cb(vlog_node_t v, void *context)
{
   hset_t *seen = context;

   vlog_node_t dt = vlog_type(v);
   if (vlog_kind(dt) == V_ENUM_DECL && !hset_contains(seen, dt)) {
      hset_insert(seen, dt);
      vlog_check_enum_range(dt, true);
   }
}

static void check_path_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 30.4.5

   if (vlog_subkind(v) != V_PATH_PARALLEL || vlog_params(v) != 1
       || vlog_stmts(v) != 1)
      return;

   vlog_node_t in = vlog_param(v, 0);
   if (vlog_kind(in) == V_EVENT)
      in = vlog_value(in);

   int64_t left, right;
   const unsigned from = vlog_path_terminal(in, &left, &right);
   const unsigned to = vlog_path_terminal(vlog_stmt(v, 0), &left, &right);

   if (from != to && !vlog_seen_before(v))
      rule_at(vlog_loc(v), "the terminals of a parallel path should have the "
              "same width but have %u and %u bits", from, to);
}

static void find_unbound_cb(vlog_node_t v, void *context)
{
   bool *found = context;
   *found |= !vlog_has_ref(v);
}

static void check_cast_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 11.4.14

   vlog_node_t value = vlog_value(v);
   if (vlog_kind(value) != V_STREAM || vlog_subkind(v) != V_CAST_TYPE
       || vlog_is_string(v))
      return;

   bool found = false;
   vlog_visit_only(value, find_unbound_cb, &found, V_HIER_REF);
   if (found)
      return;

   const unsigned from = vlog_width(value), to = vlog_size(vlog_type(v));
   if (from < to && !vlog_seen_before(v))
      rule_at(vlog_loc(v), "the streaming concatenation has %u bits but the "
              "type of the cast has %u: zeros are added on the right", from, to);
}

static void check_folded_values(vlog_node_t mod)
{
   // Checks which depend on the values of parameters

   replication_ctx_t ctx = {
      .operands = hset_new(64),
      .guarded = hset_new(64),
   };

   vlog_visit_only(mod, find_operands_cb, ctx.operands, V_CONCAT);
   vlog_visit_only(mod, find_const_condition_cb, ctx.guarded, V_COND_EXPR);
   vlog_visit_only(mod, find_const_condition_cb, ctx.guarded, V_COND);
   vlog_visit_only(mod, check_replication_cb, &ctx, V_CONCAT);

   hset_free(ctx.operands);
   hset_free(ctx.guarded);

   vlog_visit_only(mod, check_path_cb, NULL, V_PATH_DECL);
   vlog_visit_only(mod, check_cast_cb, NULL, V_CAST);

   hset_t *seen = hset_new(16);
   vlog_visit_only(mod, check_enum_cb, seen, V_TYPE_DECL);
   vlog_visit_only(mod, check_enum_cb, seen, V_VAR_DECL);
   hset_free(seen);
}

void vlog_fold(vlog_node_t mod, mir_context_t *mc, jit_t *j)
{
   fold_ctx_t ctx = {
      .mir = mc,
      .jit = j,
      .analysis = vlog_kind(mod) != V_INST_BODY,
   };

   if (vlog_has_type_params(mod))
      return;   // Values may depend on the types

   // The functions may have changed since they were last evaluated
   mir_forget_names(mc);

   const int base_errors = error_count();
   do {
      ctx.funcdeps = hset_new(4);
      ctx.prefixes = hset_new(4);
      ctx.retry = false;
      ctx.later = 0;
      vlog_rewrite(mod, vlog_fold_pre_cb, vlog_fold_post_cb, &ctx);
      hset_free(ctx.funcdeps);
      hset_free(ctx.prefixes);
   } while (ctx.retry && error_count() == base_errors);

   if (vlog_kind(mod) == V_INST_BODY && error_count() == base_errors)
      check_folded_values(mod);
}

bool vlog_fold_value(vlog_node_t v, mir_context_t *mc, jit_t *j,
                     int64_t *value)
{
   // Evaluate an integer expression if it is constant

   if (vlog_get_const(v, value))
      return true;

   fold_ctx_t ctx = {
      .mir = mc,
      .jit = j,
      .funcdeps = hset_new(4),
   };

   vlog_node_t result = NULL;
   switch (get_fold_state(v, &ctx)) {
   case FOLD_CONST:
   case FOLD_POSSIBLE:
      result = fold_call_thunk(v, &ctx);
      break;
   default:
      break;
   }

   hset_free(ctx.funcdeps);

   return result != NULL && vlog_get_const(result, value);
}

static mir_context_t *parse_mir;
static jit_t         *parse_jit;

void vlog_fold_tools(mir_context_t *mc, jit_t *j)
{
   // Used for the constants which the parser must evaluate

   parse_mir = mc;
   parse_jit = j;
}

bool vlog_finish_unit(vlog_node_t v)
{
   // Check and simplify a design unit which is created by the parser

   if (error_count() > 0 || parse_mir == NULL)
      return false;

   vlog_check(v);

   if (error_count() > 0)
      return false;

   vlog_simp(v);
   vlog_fold(v, parse_mir, parse_jit);

   return error_count() == 0;
}

static void fold_with_retry(vlog_node_t v, fold_ctx_t *ctx)
{
   const int base_errors = error_count();
   do {
      ctx->funcdeps = hset_new(4);
      ctx->prefixes = hset_new(4);
      ctx->retry = false;
      ctx->later = 0;
      vlog_rewrite(v, vlog_fold_pre_cb, vlog_fold_post_cb, ctx);
      hset_free(ctx->funcdeps);
      hset_free(ctx->prefixes);
   } while (ctx->retry && error_count() == base_errors);

   ctx->funcdeps = ctx->prefixes = NULL;
}

static void prepare_function_cb(vlog_node_t v, void *context)
{
   // A function in the design unit which is being parsed

   if (vlog_has_value(v) || !vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) != V_FUNC_DECL || (vlog_flags(d) & VLOG_F_FOLDED)
       || !vlog_is_writable(d) || vlog_stmts(d) == 0
       || hset_contains(context, d))
      return;

   hset_insert(context, d);

   vlog_visit_only(d, prepare_function_cb, context, V_USER_FCALL);

   const int base_errors = error_count();
   vlog_check(d);

   if (error_count() != base_errors)
      return;

   vlog_simp(d);

   fold_ctx_t ctx = {
      .mir = parse_mir,
      .jit = parse_jit,
   };
   fold_with_retry(d, &ctx);
}

vlog_param_state_t vlog_fold_param(vlog_node_t v)
{
   // Evaluate a local parameter while the source is being parsed

   assert(vlog_kind(v) == V_LOCALPARAM);

   const int base_errors = error_count();

   if (parse_mir == NULL)
      return VLOG_PARAM_ERROR;

   mir_forget_names(parse_mir);

   hset_t *seen = hset_new(4);
   vlog_visit_only(v, prepare_function_cb, seen, V_USER_FCALL);
   hset_free(seen);

   vlog_check(v);

   if (error_count() != base_errors)
      return VLOG_PARAM_ERROR;

   vlog_simp(v);

   fold_ctx_t ctx = {
      .mir = parse_mir,
      .jit = parse_jit,
   };
   fold_with_retry(v, &ctx);

   if (error_count() != base_errors)
      return VLOG_PARAM_ERROR;

   ctx.funcdeps = hset_new(4);

   fold_state_t state = get_fold_state(vlog_value(v), &ctx);
   if (state != FOLD_NON_CONST)
      state = MAX(state, get_type_state(vlog_type(v), &ctx));

   hset_free(ctx.funcdeps);

   if (state == FOLD_LATER)
      return VLOG_PARAM_DEPENDENT;

   vlog_node_t value = vlog_value(v);
   while (vlog_kind(value) == V_REF
          && vlog_kind(vlog_ref(value)) == V_LOCALPARAM)
      value = vlog_value(vlog_ref(value));

   if (value != vlog_value(v))
      vlog_set_value(v, value);

   switch (vlog_kind(value)) {
   case V_REF:    // Name of an enumeration
   case V_NUMBER:
   case V_STRING:
   case V_REAL:
      return VLOG_PARAM_CONST;
   default:
      error_at(vlog_loc(v), "sorry, the value of parameter %pQ cannot be "
               "evaluated here", vlog_ident(v));
      return VLOG_PARAM_ERROR;
   }
}

static vlog_node_t fold_message_arg(vlog_node_t v, fold_ctx_t *ctx)
{
   if (vlog_kind(v) == V_REF && vlog_kind(vlog_ref(v)) == V_LOCALPARAM) {
      vlog_node_t value = vlog_value(vlog_ref(v));
      if (vlog_kind(value) == V_STRING)
         return value;
   }

   switch (vlog_kind(v)) {
   case V_STRING:
   case V_REAL:
      return v;
   default:
      break;
   }

   ctx->nonconst = NULL;

   switch (get_fold_state(v, ctx)) {
   case FOLD_CONST:
   case FOLD_POSSIBLE:
      {
         const int base_errors = error_count();
         vlog_node_t value = fold_call_thunk(v, ctx);
         if (value == NULL && error_count() == base_errors)
            error_at(vlog_loc(v), "sorry, a value of this type is not "
                     "supported here");
         return value;
      }
   default:
      fold_report_non_const(v, ctx);
      return NULL;
   }
}

static void format_padded(text_buf_t *tb, const char *str, int len,
                          int width, bool left, char pad)
{
   if (!left && len < width)
      tb_repeat(tb, pad, width - len);

   tb_catn(tb, str, len);

   if (left && len < width)
      tb_repeat(tb, ' ', width - len);
}

static void format_chars(text_buf_t *tb, number_t n)
{
   if (!number_is_defined(n))
      return;

   for (int i = number_width(n) / 8 - 1; i >= 0; i--) {
      const char ch = number_byte(n, i);
      if (ch != '\0')
         tb_append(tb, ch);
   }
}

static void format_radix(text_buf_t *tb, number_t n, int shift)
{
   const int width = number_width(n), ndigits = (width + shift - 1) / shift;
   for (int i = ndigits - 1; i >= 0; i--) {
      int digit = 0, nx = 0, nz = 0, nbits = 0;
      for (int j = 0; j < shift && i * shift + j < width; j++, nbits++) {
         switch (number_bit(n, i * shift + j)) {
         case LOGIC_1: digit |= 1 << j; break;
         case LOGIC_X: nx++; break;
         case LOGIC_Z: nz++; break;
         default: break;
         }
      }

      if (nx == 0 && nz == 0)
         tb_append(tb, "0123456789abcdef"[digit]);
      else if (nx == nbits)
         tb_append(tb, 'x');
      else if (nz == nbits)
         tb_append(tb, 'z');
      else
         tb_append(tb, nx > 0 ? 'X' : 'Z');
   }
}

static void format_decimal(text_buf_t *tb, number_t n)
{
   const int width = number_width(n);

   if (!number_is_defined(n)) {
      int nx = 0, nz = 0;
      for (int i = 0; i < width; i++) {
         const vlog_logic_t bit = number_bit(n, i);
         nx += bit == LOGIC_X;
         nz += bit == LOGIC_Z;
      }

      if (nx > 0)
         tb_append(tb, nx == width ? 'x' : 'X');
      else
         tb_append(tb, nz == width ? 'z' : 'Z');
      return;
   }

   const bool negative =
      number_signed(n) && number_bit(n, width - 1) == LOGIC_1;

   // Accumulate decimal digits, least significant first
   const int max = width / 3 + 2;
   uint8_t *digits LOCAL = xcalloc(max);
   int ndigits = 1;

   for (int i = width - 1; i >= 0; i--) {
      int carry = (number_bit(n, i) == LOGIC_1) ^ negative;
      for (int j = 0; j < ndigits; j++) {
         const int d = digits[j] * 2 + carry;
         digits[j] = d % 10;
         carry = d / 10;
      }

      if (carry > 0)
         digits[ndigits++] = carry;
   }

   if (negative) {
      // The magnitude is one more than the inverse
      int pos = 0;
      while (pos < ndigits && digits[pos] == 9)
         digits[pos++] = 0;

      digits[pos]++;
      ndigits = MAX(ndigits, pos + 1);

      tb_append(tb, '-');
   }

   while (ndigits > 0)
      tb_append(tb, '0' + digits[--ndigits]);
}

static bool format_arg(text_buf_t *out, vlog_node_t v, char conv, int width,
                       int precision, bool left, char pad, fold_ctx_t *ctx)
{
   LOCAL_TEXT_BUF tb = tb_new();

   if (vlog_kind(v) == V_SYS_FCALL && icmp(vlog_ident(v), "$sformatf")) {
      // The first argument is the time scale
      if (!format_message(tb, v, 1, ctx))
         return false;

      format_padded(out, tb_get(tb), tb_len(tb), width, left, pad);
      return true;
   }

   vlog_node_t value = fold_message_arg(v, ctx);
   if (value == NULL)
      return false;

   if (vlog_kind(value) == V_REAL) {
      const char lower = tolower_iso88591(conv);
      const char fmt =
         lower == 'e' || lower == 'f' || lower == 'g' ? conv : 'g';
      const char spec[] = { '%', '.', '*', fmt, '\0' };
      char *str LOCAL =
         xasprintf(spec, precision < 0 ? 6 : precision, vlog_dval(value));
      format_padded(out, str, strlen(str), width, left, pad);
      return true;
   }

   number_t n = vlog_number(value);
   const int nbits = number_width(n);

   switch (conv) {
   case 's':
      format_chars(tb, n);
      if (width < 0 && vlog_kind(value) != V_STRING)
         width = nbits / 8;
      break;
   case 'c':
      if (number_is_defined(n))
         tb_append(tb, number_byte(n, 0));
      break;
   case 'h':
   case 'x':
   case 'o':
   case 'b':
      {
         format_radix(tb, n, conv == 'b' ? 1 : (conv == 'o' ? 3 : 4));

         const char *str = tb_get(tb);
         if (width >= 0) {
            while (str[0] == '0' && str[1] != '\0')
               str++;
         }

         format_padded(out, str, strlen(str), width, left, '0');
      }
      return true;
   case 'e':
   case 'E':
   case 'f':
   case 'g':
   case 'G':
      if (number_is_defined(n)) {
         const char spec[] = { '%', '.', '*', conv, '\0' };
         char *str LOCAL = xasprintf(spec, precision < 0 ? 6 : precision,
                                     (double)number_integer(n));
         tb_cat(tb, str);
         break;
      }
      // Fall-through
   default:
      format_decimal(tb, n);
      if (width < 0) {
         // Enough for the largest value of this size
         const bool issigned = number_signed(n);
         width = ((nbits - issigned) * 146L + 484) / 485 + issigned;
      }
      break;
   }

   format_padded(out, tb_get(tb), tb_len(tb), width, left, pad);
   return true;
}

static bool format_message(text_buf_t *tb, vlog_node_t call, int first,
                           fold_ctx_t *ctx)
{
   // Format the arguments in the same way as $display

   const int nparams = vlog_params(call);
   for (int i = first; i < nparams; i++) {
      vlog_node_t p = vlog_param(call, i);

      if (vlog_kind(p) == V_EMPTY) {
         tb_append(tb, ' ');
         continue;
      }
      else if (vlog_kind(p) == V_SYS_FCALL) {
         if (!format_arg(tb, p, 'd', -1, -1, false, ' ', ctx))
            return false;

         continue;
      }

      vlog_node_t value = fold_message_arg(p, ctx);
      if (value == NULL)
         return false;
      else if (vlog_kind(value) != V_STRING) {
         if (!format_arg(tb, value, 'd', -1, -1, false, ' ', ctx))
            return false;

         continue;
      }

      LOCAL_TEXT_BUF text = tb_new();
      format_chars(text, vlog_number(value));

      for (const char *s = tb_get(text); *s; s++) {
         if (*s != '%') {
            tb_append(tb, *s);
            continue;
         }

         const char *start = s++;

         bool left = false;
         if (*s == '-') {
            left = true;
            s++;
         }

         char pad = ' ';
         if (*s == '0' && isdigit_iso88591(s[1]))
            pad = *s++;

         int width = -1, precision = -1;
         if (isdigit_iso88591(*s))
            width = strtol(s, (char **)&s, 10);

         if (*s == '.')
            precision = strtol(s + 1, (char **)&s, 10);

         const char conv = tolower_iso88591(*s);
         switch (conv) {
         case '%':
            tb_append(tb, '%');
            break;
         case 'm':
            format_padded(tb, ctx->scope, strlen(ctx->scope), width, left, pad);
            break;
         case 'd':
         case 'h':
         case 'x':
         case 'o':
         case 'b':
         case 's':
         case 'c':
         case 'e':
         case 'f':
         case 'g':
         case 't':
         case 'p':
            if (++i < nparams) {
               if (conv == 'p' && width < 0)
                  width = 0;

               // The case is only important for real numbers
               const char fmt = conv == 'e' || conv == 'g' ? *s : conv;

               if (!format_arg(tb, vlog_param(call, i), fmt, width, precision,
                               left, pad, ctx))
                  return false;
            }
            break;
         default:
            warn_at(vlog_loc(p), "unknown format specifier '%.*s'",
                    (int)(s - start) + (*s != '\0'), start);
            break;
         }

         if (*s == '\0')
            break;
      }
   }

   return true;
}

bool vlog_fold_message(vlog_node_t call, mir_context_t *mc, jit_t *j,
                       const char *scope, text_buf_t *tb)
{
   // Format the message of an elaboration system task

   fold_ctx_t ctx = {
      .mir = mc,
      .jit = j,
      .funcdeps = hset_new(4),
      .scope = scope,
   };

   int first = 0;
   if (icmp(vlog_ident(call), "$fatal") && vlog_params(call) > 0
       && vlog_kind(vlog_param(call, 0)) != V_STRING)
      first = 1;   // Skip the finish number

   const bool ok = format_message(tb, call, first, &ctx);

   hset_free(ctx.funcdeps);
   return ok;
}
