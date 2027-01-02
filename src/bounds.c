//
//  Copyright (C) 2011-2025  Nick Gasson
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
#include "option.h"
#include "phase.h"
#include "type.h"

#include <assert.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <inttypes.h>

static void bounds_check_assignment(tree_t target, tree_t value);

typedef struct interval interval_t;

struct interval {
   int64_t     low;
   int64_t     high;
   interval_t *next;
};

#define bounds_error(t, ...) \
   do { error_at(tree_loc(t), __VA_ARGS__); } while (0)

static void bounds_check_string_literal(tree_t t)
{
   type_t type = tree_type(t);
   assert(!type_is_unconstrained(type));

   int64_t expect;
   if (folded_length(range_of(type, 0), &expect) && expect != tree_chars(t))
      bounds_error(t, "expected %"PRIi64" elements in string literal but "
                   "have %d", expect, tree_chars(t));
}

static void format_type_range(diag_t *d, type_t type, range_kind_t dir,
                              int64_t low, int64_t high)
{
   text_buf_t *tb = diag_text_buf(d);

   if (dir == RANGE_DOWNTO) {
      to_string(tb, type, high);
      tb_cat(tb, " downto ");
      to_string(tb, type, low);
   }
   else {
      to_string(tb, type, low);
      tb_cat(tb, " to ");
      to_string(tb, type, high);
   }
}

static void add_hint_string(diag_t *d, tree_t where)
{
   const char *what = "";
   switch (tree_kind(where)) {
   case T_VAR_DECL:
   case T_SIGNAL_DECL:
   case T_CONST_DECL:
   case T_REF:          what = class_str(class_of(where)); break;
   case T_PARAM_DECL:   what = "parameter"; break;
   case T_PORT_DECL:    what = "port"; break;
   case T_GENERIC_DECL: what = "generic"; break;
   case T_ALIAS:        what = "alias"; break;
   default: return;
   }

   diag_printf(d, " for %s %pI", what, tree_ident(where));
}

static void bounds_check_scalar(tree_t value, type_t type, tree_t hint)
{
   if (type_is_generic(type))
      return;   // Cannot check yet

   tree_t r = range_of(type, 0);

   bool error = false;
   int64_t low, high, folded;
   double rlow, rhigh;
   if (folded_bounds(r, &low, &high)) {
      if (folded_int(value, &folded))
         error = (folded < low || folded > high);
   }
   else if (folded_bounds_real(r, &rlow, &rhigh)) {
      double folded_f;
      if (folded_real(value, &folded_f)) {
         error  = (folded_f < rlow || folded_f > rhigh);
         folded = FLOAT_BITS(folded_f);
         low    = FLOAT_BITS(rlow);
         high   = FLOAT_BITS(rhigh);
      }
   }

   if (error) {
      diag_t *d = diag_new(DIAG_ERROR, tree_loc(value));
      diag_printf(d, "value ");
      to_string(diag_text_buf(d), type, folded);
      diag_printf(d, " outside of %pT range ", type);
      format_type_range(d, type, tree_subkind(r), low, high);

      if (hint != NULL)
         add_hint_string(d, hint);

      diag_emit(d);
   }
}

static bool bounds_is_base_operand(tree_t decl, type_t type, tree_t value)
{
   // LRM 08 section 5.2.3.1: the operands of a predefined operator belong
   // to the base type whose range may be larger than the declared one

   switch (tree_subkind(decl)) {
   case S_ADD:
   case S_SUB:
   case S_MUL:
   case S_DIV:
   case S_MOD:
   case S_REM:
   case S_NEGATE:
   case S_ABS:
   case S_IDENTITY:
   case S_SCALAR_EQ:
   case S_SCALAR_NEQ:
   case S_SCALAR_LT:
   case S_SCALAR_LE:
   case S_SCALAR_GT:
   case S_SCALAR_GE:
      break;
   case S_EXP:
      if (type_kind(type) == T_REAL)
         break;
      // Fall-through
   default:
      return false;
   }

   int64_t folded;
   switch (type_kind(type)) {
   case T_REAL:
      return true;
   case T_INTEGER:
      return folded_int(value, &folded)
         && folded >= INT32_MIN && folded <= INT32_MAX;
   default:
      return false;
   }
}

static void bounds_check_array(tree_t value, type_t type, tree_t hint)
{
   if (type_is_unconstrained(type))
      return;

   type_t value_type = tree_type(value);
   if (type_is_unconstrained(value_type))
      return;

   const int ndims = dimension_of(type);
   for (int i = 0; i < ndims; i++) {
      int64_t target_w, value_w;
      if (!folded_length(range_of(type, i), &target_w))
         continue;
      else if (!folded_length(range_of(value_type, i), &value_w))
         continue;
      else if (target_w != value_w) {
         diag_t *d = diag_new(DIAG_ERROR, tree_loc(value));
         diag_printf(d, "length of ");
         if (i > 0)
            diag_printf(d, "dimension %d of ", i + 1);
         diag_printf(d, "value %"PRIi64" does not match length of target %"
                     PRIi64, value_w, target_w);
         if (hint != NULL)
            add_hint_string(d, hint);

         diag_emit(d);
      }
   }
}

static void bounds_check_predef_op(tree_t t)
{
   tree_t decl = tree_ref(t);
   bool is_equality;

   const subprogram_kind_t kind = tree_subkind(decl);
   switch (kind) {
   case S_ARRAY_EQ:
   case S_ARRAY_NEQ:
      // Warn if calling the predefined array equality operators and the
      // left and right hand sides have different lengths as this always
      // returns FALSE
      is_equality = true;
      break;

   case S_IEEE_LOGICAL:
   case S_ARRAY_AND:
   case S_ARRAY_OR:
   case S_ARRAY_XOR:
   case S_ARRAY_NAND:
   case S_ARRAY_NOR:
   case S_ARRAY_XNOR:
      // Logical operators require operands of the same length.
      is_equality = false;
      break;

   default:
      return;
   }

   assert(tree_params(t) == 2);

   type_t ltype = tree_type(tree_value(tree_param(t, 0)));
   type_t rtype = tree_type(tree_value(tree_param(t, 1)));

   const int ndims = dimension_of(ltype);
   for (int i = 0; i < ndims; i++) {
      tree_t left_r = range_of(ltype, i);
      tree_t right_r = range_of(rtype, i);

      int64_t left_len;
      if (!folded_length(left_r, &left_len))
         continue;

      int64_t right_len;
      if (!folded_length(right_r, &right_len))
         continue;

      if (left_len != right_len) {
         diag_t *d;
         d = diag_new(DIAG_WARN, tree_loc(t));
         if (is_equality) {
            diag_printf(d, "call to predefined operator %pI always returns %s",
                        tree_ident(t), kind == S_ARRAY_EQ ? "FALSE" : "TRUE");
         }
         else {
            diag_printf(d, "arguments in call to %soperator %pI have "
                        "different lengths",
                        kind != S_IEEE_LOGICAL ? "predefined " : "",
                        tree_ident(t));
         }
         diag_hint(d, tree_loc(t), "left length is %"PRIi64" but right "
                   "length is %"PRIi64, left_len, right_len);
         diag_emit(d);
         break;
      }
   }
}

static tree_t bounds_check_call_args(tree_t t)
{
   tree_t decl = tree_ref(t);

   const int nparams = tree_params(t);
   const int nports  = tree_ports(decl);

   bool known_arg_length = true;

   for (int i = 0; (i < nparams) && (i < nports); i++) {
      tree_t param = tree_param(t, i), port;
      switch (tree_subkind(param)) {
      case P_POS:
         port = tree_port(decl, tree_pos(param));
         break;
      case P_NAMED:
         port = tree_ref(name_to_ref(tree_name(param)));
         break;
      default:
         should_not_reach_here();
      }
      assert(tree_kind(port) == T_PARAM_DECL);

      tree_t value = tree_value(param);

      type_t ftype = tree_type(port);
      type_t atype = tree_type(value);

      if (type_is_array(ftype)) {
         // Check bounds of constrained array parameters

         if (type_is_unconstrained(atype)) {
            known_arg_length = false;
            continue;
         }
         else if (type_is_unconstrained(ftype))
            continue;

         const int ndims = dimension_of(ftype);

         for (int j = 0; j < ndims; j++) {
            tree_t formal_r = range_of(ftype, j);
            tree_t actual_r = range_of(atype, j);

            int64_t f_len, a_len;
            if (!folded_length(formal_r, &f_len))
               continue;
            else if (!folded_length(actual_r, &a_len)) {
               known_arg_length = false;
               continue;
            }

            if (f_len != a_len) {
               diag_t *d = diag_new(DIAG_ERROR, tree_loc(param));
               diag_printf(d, "actual length %"PRIi64, a_len);
               if (ndims > 1)
                  diag_printf(d, " for dimension %d", j + 1);
               diag_printf(d, " does not match formal length %"PRIi64
                           " for parameter %pI", f_len, tree_ident(port));
               diag_emit(d);
            }
         }
      }
      else if (type_is_scalar(ftype)
               && !bounds_is_base_operand(decl, ftype, value))
         bounds_check_scalar(value, ftype, port);
   }

   if (tree_kind(decl) == T_GENERIC_DECL)
      return t;

   if (known_arg_length)
      bounds_check_predef_op(t);

   return t;
}

static bool index_in_range(tree_t index, int64_t low, int64_t high,
                           int64_t *value)
{
   int64_t folded;
   if (folded_int(index, &folded)) {
      *value = folded;
      return folded >= low && folded <= high;
   }

   return true;
}

static bool bounds_check_index(tree_t index, type_t type, range_kind_t kind,
                               const char *what, int64_t low, int64_t high)
{
   int64_t folded;
   if (!index_in_range(index, low, high, &folded) && low <= high) {
      diag_t *d = diag_new(DIAG_ERROR, tree_loc(index));
      diag_printf(d, "%s index ", what);
      to_string(diag_text_buf(d), type, folded);
      diag_printf(d, " outside of %pT range ", type);
      format_type_range(d, type, kind, low, high);
      diag_emit(d);

      return false;
   }

   return true;
}

static void bounds_check_array_ref(tree_t t)
{
   tree_t value = tree_value(t);

   if (!tree_has_type(value))
      return;
   else if (tree_flags(t) & TREE_F_ELIDE_BOUNDS)
      return;

   type_t value_type = tree_type(value);

   const bool unconstrained = type_is_unconstrained(value_type);
   const bool value_is_ref = tree_kind(value) == T_REF;

   int nstatic = 0;
   const int nparams = tree_params(t);
   for (int i = 0; i < nparams; i++) {
      tree_t p = tree_param(t, i);
      tree_t pvalue = tree_value(p);
      bool checked = false;

      if (!unconstrained) {
         tree_t r = range_of(value_type, i);
         type_t index_type = index_type_of(value_type, i);
         const range_kind_t dir = tree_subkind(r);

         int64_t ivalue, low, high;
         if (folded_int(pvalue, &ivalue) && folded_bounds(r, &low, &high)) {
            checked = true;

            if (ivalue < low || ivalue > high) {
               diag_t *d = diag_new(DIAG_ERROR, tree_loc(pvalue));
               diag_printf(d, "array");
               if (tree_kind(value) == T_REF)
                  diag_printf(d, " %pI", tree_ident(value));
               diag_printf(d, " index ");
               to_string(diag_text_buf(d), index_type, ivalue);
               diag_printf(d, " outside of %pT range ", index_type);
               format_type_range(d, index_type, dir, low, high);

               diag_emit(d);
            }
         }
      }

      if (value_is_ref && nparams == 1 && tree_kind(pvalue) == T_REF) {
         // Automatically elide bounds check in cases like
         //
         //   for i in x'range loop
         //     y := a(x);  -- Always in bounds

         type_t ptype = tree_type(pvalue);
         if (type_kind(ptype) == T_SUBTYPE && type_has_constraint(ptype)) {
            tree_t c = type_constraint(ptype);
            if (tree_subkind(c) == C_RANGE) {
               tree_t r = tree_range(c, 0);
               if (tree_subkind(r) == RANGE_EXPR) {
                  tree_t r_attr = tree_value(r);
                  assert(tree_kind(r_attr) == T_ATTR_REF);
                  tree_t r_base = tree_name(r_attr);
                  checked |= (tree_kind(r_base) == T_REF &&
                              tree_ref(r_base) == tree_ref(value));
               }
            }
         }
      }

      if (checked)
         nstatic++;
   }

   if (nstatic == nparams)
      tree_set_flag(t, TREE_F_ELIDE_BOUNDS);
}

static void bounds_check_array_slice(tree_t t)
{
   tree_t value = tree_value(t);

   if (!tree_has_type(value))
      return;

   type_t value_type = tree_type(value);

   if (type_is_unconstrained(value_type))
      return;

   tree_t b = range_of(value_type, 0);
   tree_t r = tree_range(t, 0);

   int64_t blow, bhigh;
   if (!folded_bounds(b, &blow, &bhigh))
      return;

   int64_t rlow, rhigh;
   if (!folded_bounds(r, &rlow, &rhigh))
      return;

   if (rlow > rhigh)
      return;  // Null range

   type_t index_type = index_type_of(value_type, 0);
   const range_kind_t dir = tree_subkind(b);

   int64_t folded;
   const char *error = NULL;
   if (!index_in_range(tree_left(r), blow, bhigh, &folded))
      error = "left";
   else if (!index_in_range(tree_right(r), blow, bhigh, &folded))
      error = "right";

   if (error) {
      diag_t *d = diag_new(DIAG_ERROR, tree_loc(r));
      diag_printf(d, "array");
      if (tree_kind(value) == T_REF)
         diag_printf(d, " %pI", tree_ident(value));
      diag_printf(d, " slice %s index ", error);
      to_string(diag_text_buf(d), index_type, folded);
      diag_printf(d, " outside of %pT range ", index_type);
      format_type_range(d, index_type, dir, blow, bhigh);

      diag_emit(d);
   }
}

static tree_t bounds_get_field_value(tree_t aggregate, tree_t field)
{
   const int nassocs = tree_assocs(aggregate);
   for (int i = 0; i < nassocs; i++) {
      tree_t a = tree_assoc(aggregate, i);
      switch (tree_subkind(a)) {
      case A_POS:
         if (tree_pos(a) == tree_pos(field))
            return tree_value(a);
         break;
      case A_NAMED:
         {
            tree_t name = tree_name(a);
            if (tree_kind(name) == T_REF && tree_has_ref(name)
                && tree_ref(name) == field)
               return tree_value(a);
         }
         break;
      default:
         break;
      }
   }

   return NULL;
}

static void bounds_check_record_elements(tree_t t, type_t elem)
{
   const int nassocs = tree_assocs(t);
   const int nfields = type_fields(elem);

   for (int i = 0; i < nfields; i++) {
      tree_t field = type_field(elem, i);
      type_t ftype = tree_type(field);
      if (!type_is_array(ftype) || !type_is_unconstrained(ftype))
         continue;

      int64_t length = -1;
      for (int j = 0; j < nassocs; j++) {
         tree_t a = tree_assoc(t, j);
         if (tree_subkind(a) == A_CONCAT || tree_subkind(a) == A_SLICE)
            continue;

         tree_t value = tree_value(a);
         if (tree_kind(value) != T_AGGREGATE)
            continue;

         tree_t fvalue = bounds_get_field_value(value, field);
         if (fvalue == NULL)
            continue;

         type_t value_type = tree_type(fvalue);
         if (type_is_none(value_type) || type_is_unconstrained(value_type))
            continue;

         int64_t this_length;
         if (!folded_length(range_of(value_type, 0), &this_length))
            continue;

         if (length == -1)
            length = this_length;
         else if (length != this_length)
            warn_at(tree_loc(fvalue), "length %"PRIi64" of element %pI does "
                    "not match length %"PRIi64" in the previous elements of "
                    "the array", this_length, tree_ident(field), length);
      }
   }
}

static void bounds_check_array_element(tree_t value, type_t type)
{
   assert(!type_is_unconstrained(type));

   type_t value_type = tree_type(value);
   if (type_is_unconstrained(value_type))
      return;

   const int ndims = dimension_of(type);
   for (int i = 0; i < ndims; i++) {
      int64_t target_w, value_w;
      if (!folded_length(range_of(type, i), &target_w))
         continue;
      else if (!folded_length(range_of(value_type, i), &value_w))
         continue;
      else if (target_w != value_w) {
         diag_t *d = diag_new(DIAG_ERROR, tree_loc(value));
         diag_printf(d, "length of ");
         if (i > 0)
            diag_printf(d, "dimension %d of ", i + 1);
         diag_printf(d, "element %"PRIi64" does not match expected length %"
                     PRIi64, value_w, target_w);

         diag_emit(d);
      }
   }
}

static void bounds_cover_choice(interval_t **isp, tree_t t, type_t type,
                                int64_t low, int64_t high)
{
   interval_t *it, *prev;
   for (it = *isp, prev = NULL;
        (it != NULL) && (it->low <= high);
        prev = it, it = it->next) {

      if ((low <= it->high) && (it->low <= high)) {
         const int64_t rlow  = MAX(low, it->low);
         const int64_t rhigh = MIN(high, it->high);
         if (type_is_integer(type)) {
            if (rlow == rhigh)
               bounds_error(t, "value %"PRIi64" is already covered", rlow);
            else
               bounds_error(t, "range %"PRIi64" to %"PRIi64" is already covered",
                            rlow, rhigh);
         }
         else if (type_is_enum(type)) {
            type_t base = type_base_recur(type);
            if (rlow == rhigh)
               bounds_error(t, "duplicate choice for %pI",
                            tree_ident(type_enum_literal(base, rlow)));
            else
               bounds_error(t, "duplicate choices for range %pI to %pI",
                            tree_ident(type_enum_literal(base, rlow)),
                            tree_ident(type_enum_literal(base, rhigh)));
         }
         it->low = MIN(low, it->low);
         it->high = MAX(high, it->high);
         return;
      }
      else if (high == it->low - 1) {
         it->low = low;
         return;
      }
      else if (low == it->high + 1) {
         it->high = high;
         return;
      }
   }

   interval_t *new = xmalloc(sizeof(interval_t));
   new->low  = low;
   new->high = high;

   if ((*isp == NULL) || (prev == NULL)) {
      new->next = *isp;
      *isp = new;
   }
   else {
      new->next = prev->next;
      prev->next = new;
   }
}

static void report_interval(diag_t *d, type_t type, range_kind_t dir,
                            int64_t low, int64_t high)
{
   if (low == high) {
      if (type_is_integer(type))
         diag_printf(d, "%"PRIi64, low);
      else if (type_is_enum(type)) {
         type_t base = type_base_recur(type);
         diag_printf(d, "%pI", tree_ident(type_enum_literal(base, low)));
      }
   }
   else
      format_type_range(d, type, dir, low, high);
}

static diag_t *bounds_missing_choice_diag(tree_t t, const loc_t *loc)
{
   // A value without a choice in a case generate statement is an error
   // during elaboration, only warn if other values are not covered
   if (tree_kind(t) == T_CASE_GENERATE)
      return diag_new(DIAG_WARN, loc);
   else
      return pedantic_diag(loc);
}

static void bounds_check_missing_choices(tree_t t, type_t type,
                                         type_t index_type, range_kind_t dir,
                                         int64_t tlow, int64_t thigh,
                                         interval_t *covered)
{
   int missing = 0;
   interval_t *it;
   int64_t walk;

   for (it = covered, walk = tlow; it != NULL; it = it->next) {
      if (it->low != walk)
         missing += it->low - walk;
      walk = it->high + 1;
   }

   if (walk != thigh + 1)
      missing += (thigh + 1 - walk);

   if (missing == 0)
      return;

   // Allow downgrade to warning for case statement but not aggregates
   diag_t *d;
   if (index_type == NULL) {
      if ((d = bounds_missing_choice_diag(t, tree_loc(t))) == NULL)
         return;
   }
   else
      d = diag_new(DIAG_ERROR, tree_loc(t));

   diag_printf(d, "missing choice%s for element%s ",
               missing > 1 ? "s" : "", missing > 1 ? "s" : "");

   int printed = 0;
   for (it = covered, walk = tlow; it != NULL; it = it->next) {
      if (it->low != walk) {
         if (printed++) diag_printf(d, ", ");
         report_interval(d, index_type ?: type, dir, walk, it->low - 1);
      }

      walk = it->high + 1;
   }

   if (walk != thigh + 1) {
      if (printed++) diag_printf(d, ", ");
      report_interval(d, index_type ?: type, dir, walk, thigh);
   }

   if (index_type == NULL)
      diag_printf(d, " of type %pT", type);
   else
      diag_printf(d, " of %pT with index type %pT", type, index_type);

   type_t base = index_type ?: type;
   while (is_anonymous_subtype(base))
      base = type_base(base);

   int64_t rlow, rhigh;
   if (!folded_bounds(range_of(index_type ?: type, 0), &rlow, &rhigh))
      return;

   if (rlow != tlow || rhigh != thigh || !type_has_ident(index_type ?: type)) {
      diag_printf(d, " range ");
      report_interval(d, index_type ?: type, dir, tlow, thigh);
   }

   diag_emit(d);
}

static void bounds_free_intervals(interval_t **list)
{
   for (interval_t *it = *list, *tmp; it != NULL; it = tmp) {
      tmp = it->next;
      free(it);
   }
   *list = NULL;
}

static void bounds_check_aggregate(tree_t t)
{
   type_t type = tree_type(t);
   if (!type_is_array(type))
      return;

   // Find the tightest bounds for the index

   type_t index_type = index_type_of(type, 0);
   if (type_is_generic(index_type))
      return;  // Cannot check yet

   int64_t low, high, clow = 0, chigh = 0;
   range_kind_t dir;

   const bool unconstrained = type_is_unconstrained(type);

   if (!unconstrained && is_anonymous_subtype(type) && tree_assocs(t) > 0
       && tree_subkind(tree_assoc(t, 0)) != A_OTHERS) {
      // The bounds of the index were taken from the choices
      int64_t ilow, ihigh;
      if (folded_bounds(range_of(type, 0), &low, &high)
          && folded_bounds(range_of(index_type, 0), &ilow, &ihigh)
          && low <= high && (low < ilow || high > ihigh))
         rule_at(tree_loc(t), "an index of the aggregate is outside of the "
                 "range of index type %pT", index_type);
   }

   if (unconstrained) {
      // Aggregate of unconstrained array type
      tree_t base_r = range_of(index_type, 0);
      if (!folded_bounds(base_r, &low, &high))
         return;

      clow = high, chigh = low;  // Actual bounds computed below
      dir = tree_subkind(base_r);
   }
   else {
      tree_t type_r = range_of(type, 0);
      if (!folded_bounds(type_r, &low, &high))
         return;

      clow = low, chigh = high;
      dir = tree_subkind(type_r);
   }

   const int ndims = dimension_of(type);
   type_t elem = type_elem(type);

   const bool check_scalar_elem = type_is_scalar(elem);
   const bool check_array_elem =
      !check_scalar_elem && ndims == 1 && type_is_array(elem)
      && !type_is_unconstrained(elem);

   interval_t *covered = NULL;
   bool known_elem_count = true;
   int next_pos = 0;
   const int nassocs = tree_assocs(t);
   for (int i = 0; i < nassocs; i++) {
      tree_t a = tree_assoc(t, i), value = tree_value(a);
      int64_t ilow = 0, ihigh = 0, count = 1;
      const assoc_kind_t akind = tree_subkind(a);

      if (akind == A_SLICE || akind == A_CONCAT) {
         type_t value_type = tree_type(value);
         if (type_is_unconstrained(value_type))
            known_elem_count = false;
         else if (!folded_length(range_of(value_type, 0), &count))
            known_elem_count = false;
      }
      else if (check_scalar_elem)
         bounds_check_scalar(value, elem, NULL);
      else if (check_array_elem)
         bounds_check_array_element(value, elem);

      switch (akind) {
      case A_NAMED:
         {
            tree_t name = tree_name(a);
            if (!bounds_check_index(name, index_type, dir,
                                    "aggregate choice", low, high))
               known_elem_count = false;
            if (folded_int(name, &ilow))
               ihigh = ilow;
            else
               known_elem_count = false;
         }
         break;

      case A_RANGE:
      case A_SLICE:
         {
            tree_t r = tree_range(a, 0);
            const range_kind_t rkind = tree_subkind(r);
            if (rkind == RANGE_TO || rkind == RANGE_DOWNTO) {
               tree_t left = tree_left(r), right = tree_right(r);

               int64_t ileft, iright;
               if (folded_int(left, &ileft) && folded_int(right, &iright)) {
                  ilow = (rkind == RANGE_TO ? ileft : iright);
                  ihigh = (rkind == RANGE_TO ? iright : ileft);

                  // Cannot check either index unless both are known
                  // since the range may be null
                  if (ilow <= ihigh) {
                     if (!bounds_check_index(left, index_type, rkind,
                                             "aggregate choice", low, high))
                        known_elem_count = false;
                     if (!bounds_check_index(right, index_type, rkind,
                                             "aggregate choice", low, high))
                        known_elem_count = false;
                  }
                  else
                     known_elem_count = false;
               }
               else
                  known_elem_count = false;

               if (ilow > ihigh && nassocs > 1 && rkind != RANGE_EXPR
                   && tree_kind(left) == T_LITERAL
                   && tree_kind(right) == T_LITERAL)
                  strict_at(tree_loc(r), "a null range is only allowed when "
                            "it is the single choice of the aggregate");

               if (count > 1 && known_elem_count && ihigh - ilow + 1 != count)
                  bounds_error(a, "discrete range has %"PRIi64" elements but "
                               "length of expression is %"PRIi64,
                               ihigh - ilow + 1, count);
               else if (!unconstrained && akind == A_SLICE && count > 1
                        && rkind != dir)
                  rule_at(tree_loc(r), "the discrete range of the elements "
                          "has the opposite direction to the index range of "
                          "the aggregate");
               else if (unconstrained && akind == A_SLICE && count > 1) {
                  // VHDL-2008 range association determines index
                  // direction for unconstrained aggregate, also made from
                  // parameters associated by slices in any standard
                  dir = rkind;
               }
            }
            else
               known_elem_count = false;
         }
         break;

      case A_OTHERS:
         known_elem_count = false;
         break;

      case A_POS:
      case A_CONCAT:
         if (dir == RANGE_TO) {
            ilow = low + next_pos;
            ihigh = ilow + count - 1;
         }
         else {
            ihigh = high - next_pos;
            ilow = ihigh - count + 1;
         }

         next_pos += count;

         if ((ilow < low || ihigh > high) && known_elem_count) {
            diag_t *d = diag_new(DIAG_ERROR, tree_loc(t));
            diag_printf(d, "expected at most %"PRIi64" positional "
                        "associations in %pT aggregate with index type %pT "
                        "range ", MAX(0, high - low + 1), type, index_type);
            format_type_range(d, index_type, dir, low, high);
            diag_emit(d);

            known_elem_count = false;
         }
         break;
      }

      if (unconstrained) {
         clow = MIN(clow, ilow);
         chigh = MAX(chigh, ihigh);
      }

      if (known_elem_count)
         bounds_cover_choice(&covered, a, index_type, ilow, ihigh);
   }

   if (known_elem_count)
      bounds_check_missing_choices(t, type, index_type, dir, clow, chigh,
                                   covered);

   bounds_free_intervals(&covered);

   // Check each sub-aggregate has the same length for an unconstrained
   // array aggregate

   if (ndims > 1) {
      int64_t length = -1;
      for (int i = 0; i < nassocs; i++) {
         tree_t a = tree_assoc(t, i);
         type_t value_type = tree_type(tree_value(a));

         if (type_is_unconstrained(value_type))
            continue;

         int64_t this_length;
         if (!folded_length(range_of(value_type, 0), &this_length))
            continue;

         if (length == -1)
            length = this_length;
         else if (length != this_length)
            bounds_error(a, "length of sub-aggregate %"PRIi64" does not match "
                         "expected length %"PRIi64, this_length, length);
      }
   }

   // All the elements of an array have the same subtype

   if (type_is_record(elem) && type_is_unconstrained(elem))
      bounds_check_record_elements(t, elem);
}

static void bounds_check_index_contraints(type_t type)
{
   if (type_kind(type) != T_SUBTYPE || !type_has_constraint(type))
      return;

   tree_t c0 = type_constraint(type);

   const constraint_kind_t kind = tree_subkind(c0);
   if (kind != C_INDEX && kind != C_RANGE)
      return;

   // Check folded range does not violate index constraints of base type

   const int ndims = dimension_of(type);
   for (int i = 0; i < ndims; i++) {
      tree_t dim = tree_range(c0, i);

      const range_kind_t dir = tree_subkind(dim);
      if (dir != RANGE_TO && dir != RANGE_DOWNTO)
         continue;

      type_t cons = kind == C_INDEX ? index_type_of(type, i) : type_base(type);
      if (type_kind(cons) == T_GENERIC)
         continue;   // Cannot check

      tree_t bounds = range_of(cons, 0);

      // Only check here if range can be determined to be non-null

      if (kind == C_RANGE && type_is_real(type)) {
         double dim_low, bounds_low;
         double dim_high, bounds_high;

         const bool is_static =
            folded_bounds_real(dim, &dim_low, &dim_high)
            && folded_bounds_real(bounds, &bounds_low, &bounds_high);

         if (!is_static)
            continue;

         const bool is_null =
            dim_low > dim_high || bounds_low > bounds_high;

         if (is_null)
            continue;

         if (dim_low < bounds_low)
            bounds_error(dir == RANGE_TO ? tree_left(dim) : tree_right(dim),
                         "%s index %g violates constraint %pT",
                         dir == RANGE_TO ? "left" : "right",
                         dim_low, cons);

         if (dim_high > bounds_high)
            bounds_error(dir == RANGE_TO ? tree_right(dim) : tree_left(dim),
                         "%s index %g violates constraint %pT",
                         dir == RANGE_TO ? "right" : "left",
                         dim_high, cons);
      }
      else {
         int64_t dim_low, bounds_low;
         int64_t dim_high, bounds_high;

         const bool is_static =
            folded_bounds(dim, &dim_low, &dim_high)
            && folded_bounds(bounds, &bounds_low, &bounds_high);

         if (!is_static)
            continue;

         const bool is_null =
            dim_low > dim_high || bounds_low > bounds_high;

         if (is_null)
            continue;

         if (type_is_enum(cons)) {
            if (dim_low < bounds_low) {
               type_t cons_base = type_base_recur(cons);
               tree_t lit = type_enum_literal(cons_base, (unsigned)dim_low);
               bounds_error(dir == RANGE_TO ? tree_left(dim) : tree_right(dim),
                            "%s index %pI violates constraint %pT",
                            dir == RANGE_TO ? "left" : "right",
                            tree_ident(lit), cons);
            }

            if (dim_high > bounds_high) {
               type_t cons_base = type_base_recur(cons);
               tree_t lit = type_enum_literal(cons_base, (unsigned)dim_high);
               bounds_error(dir == RANGE_TO ? tree_right(dim) : tree_left(dim),
                            "%s index %pI violates constraint %pT",
                            dir == RANGE_TO ? "right" : "left",
                            tree_ident(lit), cons);
            }
         }
         else if (dim_high > bounds_high)
            bounds_error(dir == RANGE_TO ? tree_right(dim) : tree_left(dim),
                         "%s index %"PRIi64" violates constraint %pT",
                         dir == RANGE_TO ? "right" : "left",
                         dim_high, cons);
         else if (dim_low < bounds_low)
            bounds_error(dir == RANGE_TO ? tree_left(dim) : tree_right(dim),
                         "%s index %"PRIi64" violates constraint %pT",
                         dir == RANGE_TO ? "left" : "right",
                         dim_low, cons);
      }
   }
}

static void bounds_check_assignment(tree_t target, tree_t value)
{
   type_t target_type = tree_type(target);

   if (type_is_scalar(target_type))
      bounds_check_scalar(value, target_type, target);
   else if (type_is_array(target_type))
      bounds_check_array(value, target_type, target);
}

static void bounds_check_object_decl(tree_t t)
{
   if (tree_has_value(t))
      bounds_check_assignment(t, tree_value(t));

   type_t type = tree_type(t);
   if (is_anonymous_subtype(type))
      bounds_check_index_contraints(type);
}

static void bounds_check_alias_decl(tree_t t)
{
   if (!tree_has_type(t))
      return;   // Alias declaration without subtype indication

   if (tree_has_value(t))
      bounds_check_assignment(t, tree_value(t));

   type_t type = tree_type(t);
   if (is_anonymous_subtype(type))
      bounds_check_index_contraints(type);
}

static void bounds_check_elem_constraint(tree_t t)
{
   type_t type = tree_type(t);
   if (is_anonymous_subtype(type))
      bounds_check_index_contraints(type);
}

static void bounds_check_type_bound(tree_t value)
{
   // The result of an expression such as -INTEGER'LOW

   type_t type = tree_type(value);
   if (!type_is_integer(type) || type_is_universal(type)
       || type_is_generic(type))
      return;

   int64_t low, high, folded;
   if (folded_int(value, &folded)
       && folded_bounds(range_of(type_base_recur(type), 0), &low, &high)
       && (folded < low || folded > high))
      rule_at(tree_loc(value), "value %"PRIi64" is outside the range of %pT",
              folded, type);
}

static void bounds_check_type_decl(tree_t t)
{
   type_t type = tree_type(t);

   if (type_is_record(type)) {
      const int nfields = type_fields(type);
      for (int i = 0; i < nfields; i++) {
         type_t ft = tree_type(type_field(type, i));
         if (is_anonymous_subtype(ft))
            bounds_check_index_contraints(ft);
      }
   }
   else if (type_is_array(type)) {
      bounds_check_index_contraints(type);

      type_t elem = type_elem(type);
      if (is_anonymous_subtype(elem))
         bounds_check_index_contraints(elem);
   }
   else if (type_is_scalar(type)) {
      int64_t low, high;
      tree_t r = range_of(type, 0);
      if (folded_bounds(r, &low, &high) && low > high)
         warn_at(tree_loc(t), "type %pT has null range", type);

      if (tree_subkind(r) == RANGE_TO || tree_subkind(r) == RANGE_DOWNTO) {
         bounds_check_type_bound(tree_left(r));
         bounds_check_type_bound(tree_right(r));
      }
   }
}

static void bounds_check_subtype_decl(tree_t t)
{
   bounds_check_index_contraints(tree_type(t));
}

static void bounds_check_interface_decl(tree_t t)
{
   const class_t class = tree_class(t);
   if (class == C_FUNCTION || class == C_PROCEDURE || class == C_PACKAGE)
      return;

   const port_mode_t mode = tree_subkind(t);
   if (mode != PORT_ARRAY_VIEW && mode != PORT_RECORD_VIEW && tree_has_value(t))
      bounds_check_assignment(t, tree_value(t));

   type_t type = tree_type(t);
   if (is_anonymous_subtype(type))
      bounds_check_index_contraints(type);
}

static void bounds_check_signal_assign(tree_t t)
{
   int64_t last_delay = 0;
   tree_t target = tree_target(t);

   const int nwaves = tree_waveforms(t);
   for (int i = 0; i < nwaves; i++) {
      tree_t w = tree_waveform(t, i);

      if (tree_has_value(w))
         bounds_check_assignment(target, tree_value(w));

      int64_t delay = 0;
      bool delay_is_known = true;
      const bool has_delay = tree_has_delay(w);

      if (has_delay) {
         delay_is_known = folded_int(tree_delay(w), &delay);
         if (delay_is_known && delay < 0)
            bounds_error(tree_delay(w), "assignment delay may not be "
                         "negative");
      }

      if (i == 0) {
         int64_t rlimit;
         if (tree_has_reject(t) && folded_int(tree_reject(t), &rlimit)) {
            if ((rlimit < 0) && (delay >= 0))
               bounds_error(tree_reject(t), "rejection limit may not be "
                            "negative");

            if (rlimit > delay)
               bounds_error(tree_reject(t), "rejection limit may not be "
                            "greater than first assignment delay");
         }
      } else if (delay_is_known && delay <= last_delay)
         bounds_error(has_delay ? tree_delay(w) : w, "assignment delays "
                      "must be in ascending time order");

      // even if the delay isn't known, it has to be at least zero
      last_delay = delay;
   }
}

static void bounds_check_var_assign(tree_t t)
{
   bounds_check_assignment(tree_target(t), tree_value(t));
}

static void bounds_check_scalar_case(tree_t t, type_t type, bool matching)
{
   // Check that the full range of the type is covered

   tree_t type_r = range_of(type, 0);

   int64_t tlow = INT64_MIN, thigh = INT64_MAX;
   while (!folded_bounds(type_r, &tlow, &thigh)
          && type_kind(type) == T_SUBTYPE) {
      // LRM 08 section 10.9: if the case expression does not have a
      // locally static subtype then the choices must cover every value
      // of the base type
      type = type_base(type);
      type_r = range_of(type, 0);
   }

   const range_kind_t tdir = tree_subkind(type_r);

   bool have_others = false;
   interval_t *covered = NULL;

   const int nstmts = tree_stmts(t);
   for (int i = 0; i < nstmts; i++) {
      tree_t alt = tree_stmt(t, i);

      const int nchoices = tree_choices(alt);
      for (int j = 0; j < nchoices; j++) {
         tree_t a = tree_choice(alt, j);

         int64_t low = INT64_MIN, high = INT64_MAX;
         if (tree_has_name(a)) {
            int64_t pos;
            tree_t name = tree_name(a);
            if (!bounds_check_index(name, type, tdir, "case choice",
                                    tlow, thigh))
               have_others = true;
            else if (matching && folded_int(name, &pos) && pos == 8)
               have_others = true;    // Has a '-' choice
            else
               low = high = assume_int(tree_name(a));
         }
         else if (tree_ranges(a) > 0) {
            tree_t r = tree_range(a, 0);
            const range_kind_t dir = tree_subkind(r);

            if (dir == RANGE_EXPR)
               fatal_at(tree_loc(r), "locally static range not folded");

            tree_t left = tree_left(r);
            tree_t right = tree_right(r);

            if (!bounds_check_index(left, type, dir, "case choice",
                                    tlow, thigh))
               have_others = true;
            if (!bounds_check_index(right, type, dir, "case choice",
                                    tlow, thigh))
               have_others = true;

            low = assume_int(dir == RANGE_TO ? left : right);
            high = assume_int(dir == RANGE_TO ? right : left);
         }
         else {
            have_others = true;
            continue;
         }

         if (!have_others)
            bounds_cover_choice(&covered, a, type, low, high);
      }
   }

   if (!have_others)
      bounds_check_missing_choices(t, type, NULL, direction_of(type, 0),
                                   tlow, thigh, covered);

   bounds_free_intervals(&covered);
}

static void bounds_check_duplicate_choice(tree_t where, tree_t old, tree_t new,
                                          int length)
{
   for (int i = 0; i < length; i++) {
      if (get_case_choice_char(old, i) != get_case_choice_char(new, i))
         return;
   }

   diag_t *d = diag_new(DIAG_ERROR, tree_loc(new));
   diag_printf(d, "duplicate choice in case %s",
               tree_kind(where) == T_CASE_GENERATE ? "generate" : "statement");
   diag_hint(d, tree_loc(new), "repeated here");
   diag_hint(d, tree_loc(old), "previous choice for this value");
   diag_hint(d, NULL, "each value of the subtype of the expression must be "
             "represented once and only once in the set of choices");
   diag_lrm(d, STD_93, "8.8");
   diag_emit(d);
}

static void bounds_check_array_case(tree_t t, type_t type, bool matching)
{
   type_t elem = type_elem(type);
   assert(type_is_enum(elem));

   // Calculate how many values each element has
   int64_t elemsz = INT64_MAX;
   while (!folded_length(range_of(elem, 0), &elemsz)
          && type_kind(elem) == T_SUBTYPE)
      elem = type_base(elem);

   int64_t expect = -1, length = -1;

   const bool known_length =
      !type_is_unconstrained(type) && folded_length(range_of(type, 0), &length);

   if (known_length && !ipow_safe(elemsz, length, &expect))
      expect = INT64_MAX;   // Overflow

   int total_choices = 0;
   const int nstmts = tree_stmts(t);
   for (int i = 0; i < nstmts; i++)
      total_choices += tree_choices(tree_stmt(t, i));

   int64_t have = 0;
   int64_t *hashes LOCAL = xmalloc_array(total_choices, sizeof(int64_t));
   tree_t *choices LOCAL = xmalloc_array(total_choices, sizeof(tree_t));
   int hptr = 0;

   for (int i = 0; i < nstmts; i++) {
      tree_t alt = tree_stmt(t, i);

      const int nchoices = tree_choices(alt);
      for (int j = 0; j < nchoices; j++, hptr++) {
         tree_t a = tree_choice(alt, j);
         hashes[hptr] = INT64_MAX;
         choices[hptr] = NULL;

         assert(tree_ranges(a) == 0);

         if (!tree_has_name(a)) {
            have = expect;
            continue;
         }

         tree_t name = choices[hptr] = tree_name(a);

         int64_t covered = 1, pos;
         if (matching && tree_kind(name) == T_STRING) {
            const int nchars = tree_chars(name);
            for (int i = 0; i < nchars; i++) {
               if (folded_int(tree_char(name, i), &pos) && pos == 8)
                  covered *= 9;    // Has a '-' choice
            }
         }
         have += covered;

         type_t choice_type = tree_type(name);
         if (type_is_unconstrained(choice_type)) {
            error_at(tree_loc(name), "sorry, cannot determine the bounds of "
                     "this case choice");
            return;
         }

         int64_t choice_length;
         if (folded_length(range_of(choice_type, 0), &choice_length)) {
            if (length == -1) {
               length = choice_length;
               if (!ipow_safe(elemsz, length, &expect))
                  expect = INT64_MAX;
            }
            else if (choice_length != length) {
               diag_t *d = diag_new(DIAG_ERROR, tree_loc(name));
               diag_printf(d, "expected case choice to have length %"PRIi64
                           " but is %"PRIi64, length, choice_length);
               diag_hint(d, NULL, "the values of all choices for a case "
                         "expression with one-dimensional character array "
                         "type must have the same length");
               diag_lrm(d, STD_08, "10.9");
               diag_emit(d);
               return;
            }

            hashes[hptr] = encode_case_choice(name, choice_length, 0);

            for (int k = 0; k < hptr; k++) {
               if (hashes[k] == INT64_MAX)
                  continue;
               else if (hashes[hptr] == hashes[k]) {
                  tree_t old = choices[k];
                  bounds_check_duplicate_choice(t, old, name, choice_length);
               }
            }
         }
      }
   }

   if (have < expect && expect != -1) {
      const loc_t *loc = tree_loc(tree_value(t));
      diag_t *d = bounds_missing_choice_diag(t, loc);
      if (d != NULL) {
         diag_printf(d, "choices cover only %"PRIi64" of ", have);
         if (expect > 100000)
            diag_printf(d, "%"PRIi64" ** %"PRIi64, elemsz, length);
         else
            diag_printf(d, "%"PRIi64, expect);
         diag_printf(d, " possible values");

         diag_hint(d, loc, "expression has %"PRIi64" elements of type %pT, "
                   "each of which has %"PRIi64" possible values",
                   length, type_elem(type), elemsz);

         if (!known_length)
            diag_hint(d, NULL, "the case expression subtype is not locally "
                      "static so the length was derived from the choices");

         diag_emit(d);
      }
   }
}

static void bounds_check_case(tree_t t)
{
   type_t type = tree_type(tree_value(t));

   if (type_is_scalar(type))
      bounds_check_scalar_case(t, type, false);
   else if (type_is_array(type))
      bounds_check_array_case(t, type, false);
}

static void bounds_check_case_generate(tree_t t)
{
   // The choices only need to be globally static so skip these checks if
   // the value of any choice or the bounds of the subtype depend on a
   // generic: a value without a choice is found during elaboration

   type_t type = tree_type(tree_value(t));

   if (type_is_scalar(type)) {
      int64_t low, high;
      if (!folded_bounds(range_of(type, 0), &low, &high))
         return;
   }
   else if (!type_is_array(type))
      return;
   else if (!type_is_unconstrained(type)) {
      int64_t length;
      if (!folded_length(range_of(type, 0), &length))
         return;
   }

   const int nstmts = tree_stmts(t);
   for (int i = 0; i < nstmts; i++) {
      tree_t alt = tree_stmt(t, i);

      const int nchoices = tree_choices(alt);
      for (int j = 0; j < nchoices; j++) {
         tree_t a = tree_choice(alt, j);

         int64_t low, high;
         if (tree_has_name(a)) {
            tree_t name = tree_name(a);
            if (type_is_scalar(type)) {
               if (!folded_int(name, &low))
                  return;
            }
            else if (tree_kind(name) != T_STRING)
               return;
         }
         else if (tree_ranges(a) > 0
                  && !folded_bounds(tree_range(a, 0), &low, &high))
            return;
      }
   }

   bounds_check_case(t);
}

static void bounds_check_match_case(tree_t t)
{
   type_t type = tree_type(tree_value(t)), elem = type_elem_recur(type);

   const bool matching = type_eq(elem, ieee_type(IEEE_STD_ULOGIC));

   if (type_is_scalar(type))
      bounds_check_scalar_case(t, type, matching);
   else if (type_is_array(type))
      bounds_check_array_case(t, type, matching);
}

static void bounds_check_conv_integer(tree_t value, type_t from, type_t to)
{
   int64_t ival = 0;
   double rval = 0.0;
   bool folded = false;
   if (type_is_real(from)) {
      folded = folded_real(value, &rval);
      ival = (int64_t)(rval + 0.5);
   }
   else if (type_is_integer(from))
      folded = folded_int(value, &ival);

   if (folded) {
      int64_t b_low, b_high;
      if (folded_bounds(range_of(to, 0), &b_low, &b_high)
          && (ival < b_low || ival > b_high)) {
         char *argstr LOCAL = type_is_real(from)
            ? xasprintf("%lg", rval) : xasprintf("%"PRIi64, ival);
         bounds_error(value, "type conversion argument %s out of "
                      "bounds %"PRIi64" to %"PRIi64, argstr, b_low, b_high);
      }
   }
}

static void bounds_check_conv_array(tree_t value, type_t from, type_t to)
{
   const int ndims = dimension_of(to);
   assert(ndims == dimension_of(from));

   const bool to_constrained = !type_is_unconstrained(to);
   const bool from_constrained = !type_is_unconstrained(from);

   if (to_constrained && from_constrained) {
      for (int i = 0; i < ndims; i++) {
         tree_t r_to = range_of(to, i);
         tree_t r_from = range_of(from, i);

         int64_t to_length;
         if (!folded_length(r_to, &to_length))
            continue;

         int64_t from_length;
         if (!folded_length(r_from, &from_length))
            continue;

         if (to_length != from_length)
            bounds_error(value, "length of type conversion argument %"PRIi64
                         " does not match expected length %"PRIi64
                         " for constrained array subtype %pT",
                         from_length, to_length, to);
      }
   }
   else if (!to_constrained && from_constrained) {
      for (int i = 0; i < ndims; i++) {
         type_t index_type = index_type_of(to, i);
         if (type_is_generic(index_type))
            continue;

         tree_t r_to = range_of(index_type, 0);
         tree_t r_from = range_of(from, i);

         if (tree_subkind(r_from) == RANGE_EXPR)
            continue;

         int64_t low, high;
         if (!folded_bounds(r_to, &low, &high))
            continue;

         int64_t f_low, f_high;
         if (!folded_bounds(r_from, &f_low, &f_high))
            continue;
         else if (f_low > f_high)
            continue;  // Null range

         int64_t folded = 0;
         const char *error = NULL;
         if (!index_in_range(tree_left(r_from), low, high, &folded))
            error = "left";
         else if (!index_in_range(tree_right(r_from), low, high, &folded))
            error = "right";

         if (error) {
            diag_t *d = diag_new(DIAG_ERROR, tree_loc(value));
            diag_printf(d, "array ");
            if (tree_kind(value) == T_REF)
               diag_printf(d, "%pI ", tree_ident(value));
            diag_printf(d, "%s bound ", error);
            to_string(diag_text_buf(d), index_type, folded);
            diag_printf(d, " violates %pT index constraint ", to);
            format_type_range(d, index_type, tree_subkind(r_to), low, high);
            diag_emit(d);
         }
      }
   }
}

static void bounds_check_type_conv(tree_t t)
{
   tree_t value = tree_value(t);

   type_t from = tree_type(value);
   type_t to   = tree_type(t);

   if (type_is_integer(to))
      bounds_check_conv_integer(value, from, to);
   else if (type_is_array(to))
      bounds_check_conv_array(value, from, to);
}

static void bounds_check_attr_ref(tree_t t)
{
   switch (tree_subkind(t)) {
   case ATTR_LENGTH:
   case ATTR_LOW:
   case ATTR_HIGH:
   case ATTR_LEFT:
   case ATTR_RIGHT:
   case ATTR_RANGE:
   case ATTR_REVERSE_RANGE:
      if (tree_params(t) > 0) {
         type_t type = tree_type(tree_name(t));
         if (type_is_array(type)) {
            tree_t dim_tree = tree_value(tree_param(t, 0));

            int64_t dim;
            if (!folded_int(dim_tree, &dim))
               bounds_error(dim_tree, "dimension is not constant");
            else if (dim < 1 || dim > dimension_of(type))
               bounds_error(dim_tree, "invalid dimension %"PRIi64" for "
                            "type %pT", dim, type);
         }
      }
      break;

   case ATTR_IMAGE:
   case ATTR_POS:
   case ATTR_SUCC:
   case ATTR_PRED:
   case ATTR_LEFTOF:
   case ATTR_RIGHTOF:
      if (tree_params(t) > 0) {
         // LRM 08 section 16.2: the parameter must belong to the prefix
         type_t type = get_type_or_null(tree_name(t));
         tree_t value = tree_value(tree_param(t, 0));
         int64_t low, high, folded;
         if (type != NULL && type_is_scalar(type)
             && tree_kind(value) == T_LITERAL
             && folded_bounds(range_of(type_base_recur(type), 0), &low, &high)
             && folded_int(value, &folded) && (folded < low || folded > high))
            rule_at(tree_loc(value), "value %"PRIi64" is outside the range of "
                    "%pT", folded, type);
      }
      break;

   default:
      break;
   }
}

static void bounds_check_wait(tree_t t)
{
   int64_t delay = 0;
   if (tree_has_delay(t) && folded_int(tree_delay(t), &delay) && delay < 0)
      bounds_error(tree_delay(t), "wait timeout may not be negative");
}

static void bounds_check_return(tree_t t)
{
   if (!tree_has_value(t))
      return;

   tree_t value = tree_value(t);

   type_t type = tree_type(t);
   if (type_is_scalar(type))
      bounds_check_scalar(value, type, NULL);
   else if (type_is_array(type))
      bounds_check_array(value, type, NULL);
}

static void bounds_check_generic_map(tree_t t, tree_t unit)
{
   // There can be more elements in the map than generics after an error
   const int ngenmaps = MIN(tree_genmaps(t), tree_generics(unit));
   for (int i = 0; i < ngenmaps; i++) {
      tree_t m = tree_genmap(t, i);
      assert(tree_subkind(m) == P_POS);

      tree_t g = tree_generic(unit, i);
      if (tree_class(g) == C_CONSTANT)
         bounds_check_assignment(g, tree_value(m));
   }
}

static void bounds_check_port_range(tree_t formal, tree_t actual)
{
   // The nets of the actual and the formal are joined so the values that
   // pass from one to the other are not checked during simulation

   type_t ftype = tree_type(formal), atype = tree_type(actual);
   if (!type_is_scalar(ftype) || !type_is_scalar(atype))
      return;
   else if (type_is_generic(ftype) || type_is_generic(atype))
      return;
   else if (!type_const_bounds(ftype) || !type_const_bounds(atype))
      return;

   tree_t ref = name_to_ref(actual), port = name_to_ref(formal);
   if (ref == NULL || class_of(ref) != C_SIGNAL)
      return;
   else if (tree_kind(formal) == T_PORT_DECL)
      port = formal;
   else if (port == NULL)
      return;
   else
      port = tree_ref(port);

   type_t to, from;
   switch (tree_subkind(port)) {
   case PORT_IN:
      to = ftype;
      from = atype;
      break;
   case PORT_OUT:
   case PORT_INOUT:
   case PORT_BUFFER:
      to = atype;
      from = ftype;
      break;
   default:
      return;
   }

   if (type_contains(to, from))
      return;

   diag_t *d = rule_diag(tree_loc(actual));
   diag_printf(d, "subtype %pT of %s %pI has values outside the range of "
               "subtype %pT of %s %pI", from,
               to == ftype ? "signal" : "port",
               tree_ident(to == ftype ? ref : port), to,
               to == ftype ? "port" : "signal",
               tree_ident(to == ftype ? port : ref));
   diag_hint(d, NULL, "a value outside the range is an error during "
             "simulation");
   diag_emit(d);
}

typedef struct {
   int64_t low;
   int64_t high;
   tree_t  where;
} port_part_t;

static bool bounds_count_elements(type_t type, int64_t *count)
{
   // Number of scalar elements, false if not known or too large

   int64_t total = 1;
   if (type_is_record(type)) {
      total = 0;
      const int nfields = type_fields(type);
      for (int i = 0; i < nfields; i++) {
         tree_t f = type_field(type, i);
         tree_t cons = type_constraint_for_field(type, f);
         int64_t n;
         if (!bounds_count_elements(tree_type(cons ?: f), &n)
             || __builtin_add_overflow(total, n, &total))
            return false;
      }
   }
   else if (type_is_array(type)) {
      if (type_is_unconstrained(type)
          || !bounds_count_elements(type_elem(type), &total))
         return false;

      const int ndims = dimension_of(type);
      for (int i = 0; i < ndims; i++) {
         int64_t length;
         if (!folded_length(range_of(type, i), &length)
             || __builtin_mul_overflow(total, length, &total))
            return false;
      }
   }
   else if (!type_is_scalar(type))
      return false;

   *count = total;
   return true;
}

static bool bounds_port_part(tree_t name, int64_t *low, int64_t *high)
{
   // Calculate which scalar elements of a port are denoted by name. The
   // elements are counted from index zero if the port is unconstrained.

   type_t type = tree_type(name);
   int64_t count, base, last;

   switch (tree_kind(name)) {
   case T_REF:
      if (type_is_array(type) && type_is_unconstrained(type)) {
         *low = 0;
         *high = -1;
         return true;
      }
      else if (!bounds_count_elements(type, &count))
         return false;

      *low = 0;
      *high = count - 1;
      return true;

   case T_RECORD_REF:
      {
         tree_t prefix = tree_value(name);
         if (!bounds_port_part(prefix, &base, &last))
            return false;

         type_t rec = tree_type(prefix);
         const int pos = tree_pos(tree_ref(name));
         for (int i = 0; i <= pos; i++) {
            tree_t f = type_field(rec, i);
            tree_t cons = type_constraint_for_field(rec, f);
            if (!bounds_count_elements(tree_type(cons ?: f), &count))
               return false;
            else if (i < pos)
               base += count;
         }

         *low = base;
         *high = base + count - 1;
         return true;
      }

   case T_ARRAY_REF:
   case T_ARRAY_SLICE:
      {
         tree_t prefix = tree_value(name);
         type_t array = tree_type(prefix);
         if (!bounds_port_part(prefix, &base, &last))
            return false;
         else if (!bounds_count_elements(type_elem(array), &count))
            return false;

         const bool unconstrained = type_is_unconstrained(array);
         const int ndims = dimension_of(array);
         if (unconstrained && ndims > 1)
            return false;

         int64_t first = 0, length = 1, alow = 0, ahigh, ilow, ihigh;
         for (int i = 0; i < ndims; i++) {
            if (!unconstrained
                && !folded_bounds(range_of(array, i), &alow, &ahigh))
               return false;

            if (tree_kind(name) == T_ARRAY_SLICE) {
               if (!folded_bounds(tree_range(name, 0), &ilow, &ihigh))
                  return false;
            }
            else if (!folded_int(tree_value(tree_param(name, i)), &ilow))
               return false;
            else
               ihigh = ilow;

            if (!unconstrained) {
               if (ilow < alow || ihigh > ahigh)
                  return false;   // Reported elsewhere

               first *= ahigh - alow + 1;
            }

            first += ilow - alow;
            length = ihigh - ilow + 1;
         }

         int64_t end;
         if (__builtin_mul_overflow(first, count, &first)
             || __builtin_mul_overflow(length, count, &length)
             || __builtin_add_overflow(base, first, &base)
             || __builtin_add_overflow(base, length, &end))
            return false;

         *low = base;
         *high = end - 1;
         return true;
      }

   default:
      return false;
   }
}

static int bounds_compare_parts(const void *a, const void *b)
{
   const port_part_t *pa = a, *pb = b;
   if (pa->low != pb->low)
      return pa->low < pb->low ? -1 : 1;
   else
      return 0;
}

static void bounds_check_port_parts(tree_t t, tree_t port)
{
   // LRM 08 section 6.5.7.1: if a formal is associated individually then
   // every subelement must be associated exactly once

   SCOPED_A(port_part_t) parts = AINIT;

   const int nparams = tree_params(t);
   for (int i = 0; i < nparams; i++) {
      tree_t m = tree_param(t, i);
      if (tree_subkind(m) != P_NAMED)
         continue;

      tree_t name = tree_name(m);
      const tree_kind_t kind = tree_kind(name);
      if (kind == T_CONV_FUNC || kind == T_TYPE_CONV)
         name = tree_value(name);

      tree_t ref = name_to_ref(name);
      if (ref == NULL || !tree_has_ref(ref) || tree_ref(ref) != port)
         continue;
      else if (name == ref)
         return;   // Associated as a whole

      port_part_t part = { .where = name };
      if (!bounds_port_part(name, &part.low, &part.high))
         return;
      else if (part.low <= part.high)
         APUSH(parts, part);
   }

   if (parts.count == 0)
      return;

   qsort(parts.items, parts.count, sizeof(port_part_t), bounds_compare_parts);

   type_t type = tree_type(port);
   bool missing = false;

   for (int i = 1; i < parts.count; i++) {
      if (parts.items[i].low <= parts.items[i - 1].high) {
         diag_t *d = diag_new(DIAG_ERROR, tree_loc(parts.items[i].where));
         diag_printf(d, "element of formal port %pI is associated more "
                     "than once", tree_ident(port));
         diag_hint(d, tree_loc(parts.items[i - 1].where), "other association");
         diag_hint(d, tree_loc(parts.items[i].where),
                   "overlaps this association");
         diag_lrm(d, STD_08, "6.5.7.1");
         diag_emit(d);
         return;
      }
      else if (parts.items[i].low > parts.items[i - 1].high + 1)
         missing = true;
   }

   int64_t count;
   if (!type_is_unconstrained(type)) {
      if (!bounds_count_elements(type, &count))
         return;
      else if (parts.items[0].low > 0
               || parts.items[parts.count - 1].high < count - 1)
         missing = true;
   }

   if (missing) {
      // Accept elements that have a known value or are not used
      const bool error =
         tree_subkind(port) == PORT_IN && !tree_has_value(port);

      if (error && type_is_record(type) && relaxed_rules())
         return;   // Reported by the semantic checker

      diag_t *d = error ? diag_new(DIAG_ERROR, tree_loc(parts.items[0].where))
         : rule_diag(tree_loc(parts.items[0].where));
      diag_printf(d, "some elements of formal port %pI have no actual",
                  tree_ident(port));
      diag_lrm(d, STD_08, "6.5.7.1");
      diag_emit(d);
   }
}

static void bounds_check_port_map(tree_t t, tree_t unit)
{
   const int nparams = tree_params(t);
   for (int i = 0; i < nparams; i++) {
      tree_t m = tree_param(t, i);

      tree_t value = tree_value(m);
      switch (tree_kind(value)) {
      case T_OPEN:
         continue;
      case T_INERTIAL:
         value = tree_value(value);
         break;
      default:
         break;
      }

      tree_t formal = NULL;
      switch (tree_subkind(m)) {
      case P_POS:
         formal = tree_port(unit, tree_pos(m));
         break;
      case P_NAMED:
         formal = tree_name(m);
         break;
      }

      switch (tree_kind(formal)) {
      case T_TYPE_CONV:
      case T_CONV_FUNC:
         continue;   // Ignore for now
      default:
         bounds_check_assignment(formal, value);
         bounds_check_port_range(formal, value);
         break;
      }
   }

   const int nports = tree_ports(unit);
   for (int i = 0; i < nports; i++) {
      tree_t port = tree_port(unit, i);
      type_t type = tree_type(port);
      if (type_is_array(type) || type_is_record(type))
         bounds_check_port_parts(t, port);
   }
}

static tree_t bounds_visit_fn(tree_t t, void *context)
{
   switch (tree_kind(t)) {
   case T_PCALL:
   case T_FCALL:
      bounds_check_call_args(t);
      break;
   case T_ARRAY_REF:
      bounds_check_array_ref(t);
      break;
   case T_ARRAY_SLICE:
      bounds_check_array_slice(t);
      break;
   case T_AGGREGATE:
      bounds_check_aggregate(t);
      break;
   case T_SIGNAL_DECL:
   case T_CONST_DECL:
   case T_VAR_DECL:
      bounds_check_object_decl(t);
      break;
   case T_PORT_DECL:
   case T_PARAM_DECL:
   case T_GENERIC_DECL:
      bounds_check_interface_decl(t);
      break;
   case T_ALIAS:
      bounds_check_alias_decl(t);
      break;
   case T_SIGNAL_ASSIGN:
      bounds_check_signal_assign(t);
      break;
   case T_VAR_ASSIGN:
      bounds_check_var_assign(t);
      break;
   case T_CASE:
      bounds_check_case(t);
      break;
   case T_MATCH_CASE:
      bounds_check_match_case(t);
      break;
   case T_CASE_GENERATE:
      bounds_check_case_generate(t);
      break;
   case T_STRING:
      bounds_check_string_literal(t);
      break;
   case T_TYPE_CONV:
      bounds_check_type_conv(t);
      break;
   case T_ATTR_REF:
      bounds_check_attr_ref(t);
      break;
   case T_WAIT:
      bounds_check_wait(t);
      break;
   case T_RETURN:
      bounds_check_return(t);
      break;
   case T_ELEM_CONSTRAINT:
      bounds_check_elem_constraint(t);
      break;
   case T_TYPE_DECL:
      bounds_check_type_decl(t);
      break;
   case T_SUBTYPE_DECL:
      bounds_check_subtype_decl(t);
      break;
   case T_BLOCK:
      bounds_check_generic_map(t, t);
      bounds_check_port_map(t, t);
      break;
   case T_INSTANCE:
      {
         tree_t primary = primary_unit_of(tree_ref(t));
         bounds_check_generic_map(t, primary);
         bounds_check_port_map(t, primary);
      }
      break;
   case T_PACK_INST:
      bounds_check_generic_map(t, tree_ref(t));
      break;
   default:
      break;
   }

   return t;
}

void bounds_check_choices(tree_t t)
{
   // A case statement which is replaced with the alternative for its
   // constant selector is not seen by the other checks.  The value of
   // some choices may not be known yet.

   if (tree_kind(t) != T_CASE)
      return;

   type_t type = tree_type(tree_value(t));
   if (type_is_scalar(type)
       && (!type_is_universal(type) || opt_get_int(OPT_STRICT)))
      bounds_check_case_generate(t);
}

void bounds_check(tree_t top)
{
   tree_rewrite(top, NULL, bounds_visit_fn, NULL, NULL);
}
