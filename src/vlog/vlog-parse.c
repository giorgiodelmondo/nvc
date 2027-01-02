//
//  Copyright (C) 2024-2026  Nick Gasson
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
#include "lib.h"
#include "object.h"
#include "option.h"
#include "parse.h"
#include "scan.h"
#include "rt/defs.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-symtab.h"
#include "vlog/vlog-util.h"

#include <ctype.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <assert.h>
#include <inttypes.h>

typedef struct _with_clause with_clause_t;

struct _with_clause {
   with_clause_t *outer;
   vlog_node_t    method;
};

typedef struct {
   vlog_node_t source;
   vlog_node_t limit;
   vlog_node_t tcheck;
} tcheck_limit_t;

typedef struct {
   vlog_node_t port;   // Reference in the list of ports
   vlog_node_t expr;   // May be NULL
   ident_t     name;   // External name or NULL
} port_expr_t;

static parse_state_t    state;
static vlog_kind_t      param_kind;
static bool             untyped_pattern;
static bool             plain_instance;
static vlog_node_t      index_prefix;     // Array for $ in an index
static with_clause_t   *with_clause;      // Innermost iterator
static bool             in_program;
static vlog_net_kind_t  implicit_kind;
static vlog_flags_t     unconnected_drive;
static A(vlog_node_t)   delayed_nets;     // Assigned by timing checks
static A(tcheck_limit_t) delayed_limits;  // Of $setuphold and $recrem
static vlog_flags_t     lifetime;
static vlog_symtab_t   *symtab;
static vlog_node_t      last_attr;
static hash_t          *instances;
static hset_t          *module_names;
static hset_t          *unsized_numbers;
static unsigned         module_depth;
static vlog_node_t      atom_types[DT_BIT + 1];
static unsigned         next_namespace;
static unsigned         next_bind;
static loc_t            file_loc;
static A(vlog_node_t)   namespaces;
static A(port_expr_t)   port_exprs;      // Ports with an expression
static unsigned         first_port_expr;
static vlog_node_t      unit_node;
static vlog_node_t      module_node;      // Innermost module
static bool             unit_open;
static unsigned         loop_depth;
static unsigned         fork_depth;
static unsigned         genblk_count;
static ident_t          genblk_name;
static uint64_t         time_scale;
static uint64_t         time_precision;
static bool             have_timescale;
static unsigned         skipped_count;
static loc_t            skipped_loc;
static char            *skipped_reason;

typedef A(tokenq_t) token_list_t;

typedef enum {
   CHECK_ITEM_PROPERTY,
   CHECK_ITEM_SEQUENCE,
   CHECK_ITEM_CLOCKING,
   CHECK_ITEM_DEFAULT_CLOCK,
   CHECK_ITEM_DEFAULT_DISABLE,
} check_item_kind_t;

// Declaration which can be used in a concurrent assertion
typedef struct {
   check_item_kind_t  kind;
   ident_t            name;
   vlog_node_t        scope;
   ident_t            package;        // Only for items in a package
   ident_t            package_name;
   const char        *reason;         // Set if this is not supported
   token_list_t       ports;
   token_list_t       body;
} check_item_t;

typedef struct {
   ident_t      name;
   unsigned     type_first;           // Positions in the list of ports
   unsigned     type_last;
   unsigned     value_first;
   unsigned     value_last;
   token_list_t actual;
} formal_t;

typedef A(formal_t) formal_list_t;

// Concurrent assertion which is parsed again at the end of its scope
typedef struct {
   vlog_node_t   node;
   vlog_node_t   parent;
   const char   *reason;
   token_list_t  tokens;
   token_list_t  action;
} pending_check_t;

typedef struct {
   vlog_node_t node;
   vlog_node_t parent;
} open_check_t;

// Assertion or procedure which can contain sampled value functions
typedef struct {
   vlog_node_t    clock;
   vlog_node_t    disable;
   bool           started;
   A(vlog_node_t) samples;
   A(vlog_node_t) events;
} clocked_t;

typedef struct {
   hset_t *locals;
   bool    reject;
} sampled_func_t;

#define MAX_EXPAND_DEPTH  16
#define MAX_EXPAND_TOKENS 20000

// Method or initial value which is parsed at the end of the class
typedef struct {
   vlog_node_t  class;
   vlog_node_t  node;
   vlog_node_t  scope;
   bool         constructor;
   bool         done;
   token_list_t tokens;
} class_body_t;

// Initial value of a member or the arguments for the base class
typedef struct {
   vlog_node_t  class;
   vlog_node_t  member;
   vlog_node_t  scope;
   vlog_node_t  stmt;
   token_list_t tokens;
} class_value_t;

// Class or method which must be declared before the end of the scope
typedef struct {
   vlog_node_t node;
   vlog_node_t scope;
} class_forward_t;

// Value for a parameter of a class
typedef struct {
   ident_t      name;
   loc_t        loc;
   token_list_t tokens;
   bool         used;
} class_actual_t;

typedef A(class_actual_t) class_actuals_t;

typedef struct _class_template class_template_t;

// Class with the values of its parameters
typedef struct {
   vlog_node_t       class;
   class_template_t *template;
   vlog_node_t       container;
   vlog_scope_t     *scope;
   int               nparams;
} class_spec_t;

// Class with parameters which is used after its forward declaration only
typedef struct {
   vlog_node_t      class;
   vlog_node_t      outer;
   vlog_scope_t    *use;
   class_actuals_t  actuals;
   loc_t            loc;
} early_class_t;

// Class with parameters which is parsed again when it is used
struct _class_template {
   vlog_node_t       node;
   vlog_scope_t     *scope;       // Contains the declaration
   token_list_t      tokens;
   A(token_list_t)   methods;     // Bodies outside of the class
   A(class_spec_t *) specs;
   vlog_node_t       defaults;    // No values given for the parameters
   vlog_node_t       used_in;
   A(early_class_t)  early;
   bool              closed;      // The package is complete
};

typedef struct {
   class_template_t *template;
   class_actuals_t  *actuals;
   vlog_scope_t     *use;         // Scope of the values
   vlog_scope_t     *scope;       // Scope around the new class
   vlog_node_t       early;       // Node which is already in use
   vlog_node_t       class;
   vlog_node_t       container;
   ident_t           qualified;
   loc_t             loc;
   int               nparams;
   vlog_node_t       from;        // Has the values of the parameters
   bool              package;
   bool              shared;      // Not stored where it is used
   bool              create;      // In a new design unit
   bool              dependent;   // On a parameter of a module
   bool              failed;
} class_bind_t;

// Saved while another class is parsed
typedef struct {
   vlog_flags_t   lifetime;
   vlog_kind_t    param_kind;
   unsigned       loop_depth;
   unsigned       fork_depth;
   clocked_t     *clocked;
   char          *check_reason;
   with_clause_t *with_clause;
   vlog_node_t    index_prefix;
   bool           untyped;
   bool           plain;
} class_state_t;

#define MAX_SPEC_DEPTH 50

static A(class_body_t)     class_bodies;
static A(class_template_t *) class_templates;
static A(vlog_scope_t *)   class_scopes;     // Saved by push_class_scope
static hash_t             *class_specs;      // Class to class_spec_t
static hset_t             *class_spec_names;
static unsigned            spec_depth;
static vlog_node_t         spec_unit;        // Design unit for a class
static A(class_spec_t *)   unit_specs;       // Other classes in this unit
static unsigned            body_depth;       // Calls of parse_class_bodies
static A(class_value_t)    class_values;
static A(class_forward_t)  class_forwards;
static A(vlog_node_t)      modport_imports;   // Declared after the modport
static hash_t             *class_outer;    // Class which contains another
static token_list_t       *recording;
static token_list_t       *replay;
static unsigned            replay_pos;
static loc_t               replay_loc;
static char               *check_reason;   // Why it cannot be checked
static vlog_node_t         default_clock;
static clocked_t          *clocked;
static bool                in_clocking;
static A(check_item_t)     check_items;
static A(check_item_t)     package_items;
static A(pending_check_t)  pending_checks;
static A(pending_check_t)  ready_checks;
static hset_t             *randomized;      // Classes with a randomize call
static hset_t             *random_bases;    // Extended by a random class
static A(open_check_t)     open_checks;    // No disable condition
static A(ident_t)          check_names;
static hash_t             *unique_names;   // Count of names from a location
static vlog_missing_t     *missing_member; // In this generate block
static bool                syntax_error;

static const struct {
   const char *name;
   uint64_t value;
} time_units[] = {
   { "s", UINT64_C(1000000000000000) },
   { "ms", 1000000000000 },
   { "us", 1000000000 },
   { "ns", 1000000 },
   { "ps", 1000 },
   { "fs", 1 },
};

extern loc_t yylloc;

#define BEGIN_WITH_HEAD(s, t)                            \
   EXTEND(s);                                            \
   state.start_loc = (t) ? *vlog_loc(t) : LOC_INVALID;   \

#define BEGIN(s)  BEGIN_WITH_HEAD(s, NULL)

static vlog_node_t p_conditional_generate_construct(void);
static vlog_node_t p_statement_or_null(void);
static vlog_node_t p_expression(void);
static vlog_node_t p_constant_expression(void);
static vlog_node_t p_mintypmax_expression(vlog_node_t dt);
static vlog_node_t p_pattern_or_expression(vlog_node_t dt);
static vlog_node_t p_primary(void);
static vlog_node_t p_let_expression(void);
static void p_let_declaration(vlog_node_t parent);
static bool scan_let_declaration(void);
static bool is_let(vlog_node_t d);
static void skip_token(void);
static vlog_node_t p_nonbinary_expression(void);
static bool peek_binary_operator(int *prec);
static vlog_node_t p_binary_expression(vlog_node_t lhs, int min_prec,
                                       vlog_node_t dt);
static vlog_node_t p_parenthesised_expression(vlog_node_t dt);
static vlog_node_t p_operator_assignment(vlog_node_t lhs);
static vlog_node_t p_cast(vlog_node_t head);
static bool scan_type_argument(void);
static token_t peek_after_type_reference(void);
static vlog_node_t make_type_match(vlog_node_t left, vlog_node_t right,
                                   bool negate);
static vlog_node_t p_type_reference(void);
static vlog_node_t p_type_comparison(void);
static vlog_node_t p_data_type(void);
static vlog_node_t p_variable_decl_assignment(vlog_node_t datatype,
                                              vlog_kind_t kind,
                                              bool is_member);
static vlog_node_t p_variable_lvalue(void);
static vlog_node_t p_select(ident_t id);
static void p_method_call_body(vlog_node_t v);
static vlog_net_kind_t p_net_type(void);
static void add_port_net(vlog_node_t mod, vlog_node_t port,
                         vlog_net_kind_t kind);
static void p_module_or_generate_item(vlog_node_t mod);
static void p_directive_list(void);
static vlog_node_t p_module_declaration(void);
static vlog_node_t p_program_declaration(void);
static vlog_node_t p_interface_declaration(void);
static vlog_node_t p_generate_block(bool conditional);
static void p_block_item_declaration(vlog_node_t parent);
static vlog_node_t p_attribute_instance(void);
static vlog_node_t  p_drive_strength(void);
static vlog_strength_t p_strength0(void);
static vlog_strength_t p_strength1(void);
static void p_action_block(vlog_node_t parent);
static void p_property_list_of_arguments(void);
static vlog_node_t make_binary(vlog_binary_t op, vlog_node_t left,
                               vlog_node_t right, const loc_t *loc);
static vlog_node_t make_number(int value, const loc_t *loc);
static vlog_flags_t p_lifetime(void);
static vlog_node_t p_dpi_import(bool allowed);
static void p_dpi_export(void);
static vlog_node_t p_package_scoped_identifier(void);
static vlog_node_t p_type_identifier(void);
static ident_t p_identifier(void);
static vlog_node_t p_sampled_value_function(vlog_node_t error, ident_t id);
static vlog_node_t p_check_spec(bool allow_disable);
static vlog_node_t p_tf_port_item(v_port_kind_t *kind, vlog_node_t *dt,
                                  bool foreign);
static void p_list_of_arguments(vlog_node_t call);
static void p_tf_port_list(vlog_node_t tf);
static void p_tf_port_declaration(vlog_node_t tf);
static vlog_node_t p_type_declaration(vlog_node_t parent);
static bool scan_interface_type(void);
static void p_interface_typedef(vlog_node_t v);
static vlog_node_t hoist_interface_type(vlog_node_t v);
static vlog_node_t p_function_data_type_or_implicit(void);
static vlog_node_t p_virtual_interface_type(void);
static vlog_node_t p_dynamic_array_new(vlog_node_t dt);
static void p_class_declaration(vlog_node_t parent);
static void p_class_method_body(vlog_node_t class, vlog_node_t v, ident_t id);
static vlog_node_t p_class_new(vlog_node_t dt);
static vlog_node_t p_class_member(vlog_node_t class, vlog_node_t object);
static vlog_node_t p_implicit_class_handle(void);
static vlog_node_t p_method_arguments(vlog_node_t d, vlog_node_t object,
                                      ident_t id);
static vlog_node_t copy_function(vlog_node_t class);
static vlog_node_t make_reference(ident_t id);
static vlog_node_t member_of_this(vlog_node_t d, ident_t id, const char *name);
static vlog_node_t this_reference(const char *name);
static vlog_node_t own_constructor(vlog_node_t class);
static void declare_forward_class(ident_t id);
static bool is_class(vlog_node_t v);
static void p_parameter_value_assignment(vlog_node_t inst);
static void replace_class_name(void);
static vlog_node_t default_class(vlog_node_t d);
static vlog_node_t unadorned_class(vlog_node_t d, ident_t id);
static vlog_node_t open_container(vlog_scope_t *s);
static void declare_template(vlog_node_t v);
static bool p_template_method(void);
static vlog_node_t p_constant_param_expression(void);
static vlog_node_t scope_class(vlog_node_t d);
static bool is_subroutine(vlog_node_t v);
static void check_export(vlog_node_t parent, vlog_node_t pack, ident_t id);
static bool is_object_property(vlog_node_t v);
static bool scan_extern_body(void);
static bool is_constructor(vlog_node_t v);
static void p_extern_body(bool is_task, vlog_node_t dt);
static void end_class_scope(void);
static void check_visible(vlog_node_t d, vlog_node_t owner, ident_t id);
static void check_inherited(vlog_node_t d, ident_t id);
static void skip_braces(void);

typedef struct {
   ident_t   name;
   object_t *result;
   bool      interface;
} find_package_t;

static char *const *pending_files;
static int          n_pending_files;

void vlog_pending_files(char *const *files, int count)
{
   // The file which is analysed next and those which follow it in the same
   // command

   pending_files = files;
   n_pending_files = count;
}

static const char *base_name(const char *path)
{
   const char *base = path;
   for (const char *p = path; *p != '\0'; p++) {
      if (*p == '/' || *p == DIR_SEP[0])
         base = p + 1;
   }

   return base;
}

static bool is_replaced_later(lib_t lib, ident_t qual, const char *file)
{
   // An interface can be declared after the modules that use it: the unit
   // from an earlier run will be obsolete if its file is analysed again

   if (n_pending_files == 0 || lib != lib_work() || lib_is_dirty(lib, qual))
      return false;

   if (file == NULL)
      return false;

   for (int i = 0; i < n_pending_files; i++) {
      if (strcmp(base_name(pending_files[i]), base_name(file)) == 0)
         return true;
   }

   return false;
}

static bool find_package_cb(lib_t lib, void *context)
{
   find_package_t *params = context;
   ident_t qual = lib_vlog_name(lib, params->name);

   if (params->interface && lib_is_outdated(lib, qual))
      return true;   // Most likely a module that is analysed again later

   vlog_node_t v = vlog_from_object(lib_get_generic(lib, qual, NULL));
   if (v == NULL)
      ;
   else if (params->interface
            ? vlog_is_interface(v)
              && !is_replaced_later(lib, qual, loc_file_str(vlog_loc(v)))
            : vlog_kind(v) == V_PACKAGE)
      params->result = vlog_to_object(v);

   return params->result == NULL;
}

static ident_t new_unit_name(ident_t id, ident_t ext)
{
   // Names in Verilog are case sensitive but a unit is stored with its name
   // in upper case, so that VHDL can use it.  When there is another unit
   // whose name differs only in case this one is stored with the exact name.

   lib_t work = lib_work();
   ident_t qual = ident_prefix(lib_name(work), ext, '.');

   if (ident_char(id, 0) == '\\')
      return qual;

   const char *file = NULL;
   ident_t previous = lib_get_vlog_name(work, qual, &file);
   if (previous == NULL || previous == id)
      return qual;

   if (!lib_is_dirty(work, qual)) {
      // The unit may have another name now
      const char *this_file = loc_file_str(&file_loc);
      file_info_t info;

      if (this_file == NULL || !get_file_info(file, &info)
          || strcmp(base_name(file), base_name(this_file)) == 0
          || is_replaced_later(work, qual, file))
         return qual;
   }

   return lib_exact_name(work, id);
}

static vlog_node_t find_unit(ident_t id, bool interface)
{
   // Look in the working library first and then in the other libraries on
   // the command line

   find_package_t params = {
      .name      = id,
      .interface = interface
   };
   if (find_package_cb(lib_work(), &params))
      lib_for_all(find_package_cb, &params);

   vlog_node_t v = vlog_from_object(params.result);
   return v != NULL && vlog_ident2(v) == id ? v : NULL;
}

static vlog_node_t find_package(ident_t id)
{
   return vlog_symtab_own_package(symtab, id) ?: find_unit(id, false);
}

static ident_t unit_scope(void)
{
   return unit_node != NULL ? vlog_ident(unit_node) : NULL;
}

static bool is_unit_prefix(ident_t id)
{
   // Prefix for the compilation unit scope
   return icmp(id, "$unit");
}

static bool is_instance(vlog_node_t d)
{
   // True for the declaration of a name that is only used as the prefix of
   // a hierarchical name or in a port connection
   return d != NULL
      && (vlog_kind(d) == V_MOD_INST || vlog_kind(d) == V_INTERFACE_PORT);
}

static vlog_node_t interface_of(vlog_node_t d)
{
   // The declaration of the interface for an instance or port if it was
   // analysed before the module that uses it

   if (d == NULL)
      return NULL;
   else if (vlog_kind(d) == V_INTERFACE_PORT)
      return vlog_has_ident2(d) ? find_unit(vlog_ident2(d), true) : NULL;
   else if (vlog_kind(d) == V_MOD_INST && instances != NULL) {
      ident_t id = hash_get(instances, d);
      return id != NULL ? find_unit(id, true) : NULL;
   }
   else
      return NULL;
}

static vlog_node_t interface_member(vlog_node_t iface, ident_t id)
{
   vlog_node_t d = vlog_symtab_query_package(symtab, iface, id);
   if (d == NULL)
      return NULL;
   else if (vlog_kind(d) == V_PORT_DECL && vlog_has_ref(d))
      return vlog_ref(d);
   else
      return d;
}

static ident_t peek_ident(int n)
{
   // Name of the nth token which must be an identifier
   (void)peek_nth(n);
   return state.tokenq[(state.tokenq_tail + n - 1) & (TOKENQ_SIZE - 1)]
      .lval.ident;
}

static int peek_scope(void)
{
   // The number of tokens in the package or class scope prefix if there is
   // one

   if (peek() != tID)
      return 0;

   replace_class_name();

   if (peek_nth(2) != tSCOPE)
      return 0;

   int n = 2;
   while (n + 4 < TOKENQ_SIZE && peek_nth(n + 1) == tID
          && peek_nth(n + 2) == tSCOPE)
      n += 2;

   return n;
}

static vlog_node_t scope_class(vlog_node_t d)
{
   // The class if this declaration can be used as the prefix of ::

   if (d == NULL)
      return NULL;

   switch (vlog_kind(d)) {
   case V_CLASS_DECL:
      return default_class(d);
   case V_TYPE_DECL:
      if (!is_dependent_type(d) && !vlog_has_unpacked_dims(d)) {
         vlog_node_t type = vlog_get_type(d);
         return is_class(type) ? type : NULL;
      }
      // Fall-through
   default:
      return NULL;
   }
}

static vlog_node_t peek_reference(void)
{
   assert(peek() == tID);

   if (peek_scope() == 0)
      return vlog_symtab_query(symtab, peek_ident(1));

   int n = 1;
   vlog_node_t d = NULL;
   if (is_unit_prefix(peek_ident(1))) {
      if (peek_nth(3) == tID)
         d = vlog_symtab_query_unit(symtab, peek_ident(3));
      n = 3;
   }
   else if (scope_class((d = vlog_symtab_query(symtab, peek_ident(1)))) == NULL) {
      vlog_node_t pack = NULL;
      if (peek_nth(3) == tID)
         pack = find_package(peek_ident(1));

      if (pack == NULL)
         return NULL;

      d = vlog_symtab_query_package(symtab, pack, peek_ident(3));
      n = 3;
   }

   while (d != NULL && n + 2 < TOKENQ_SIZE && peek_nth(n + 1) == tSCOPE) {
      vlog_node_t class = scope_class(d), owner;
      if (class == NULL || peek_nth(n + 2) != tID)
         return NULL;

      d = vlog_class_member(class, peek_ident(n + 2), &owner);
      n += 2;
   }

   return d;
}

static void vlog_parse_error_cb(void)
{
   syntax_error = true;
   vlog_symtab_suppress(symtab);
}

static void set_timescale(uint64_t unit_value, uint64_t unit_scale,
                          uint64_t prec_value, uint64_t prec_scale)
{
   // See IEEE 1800-2017 section 22.7 for rules

   const bool valid = (unit_value == 100 || unit_value == 10 || unit_value == 1)
      && (prec_value == 100 || prec_value == 10 || prec_value == 1);

   if (!valid) {
      diag_t *d = diag_new(DIAG_ERROR, CURRENT_LOC);
      diag_printf(d, "invalid order of magnitude in `timescale directive");
      diag_hint(d, NULL, "the valid values are 1, 10, and 100");
      diag_emit(d);
   }

   time_scale = unit_value * unit_scale;
   time_precision = prec_value * prec_scale;

   if (valid && time_precision > time_scale)
      error_at(CURRENT_LOC, "the time precision cannot be larger than the "
               "time unit");
}

static uint64_t get_time_precision(void)
{
   return MAX(1, MIN(time_precision, time_scale));
}

static uint64_t round_time(uint64_t value)
{
   // Round a time in femtoseconds to the current precision
   const uint64_t prec = get_time_precision();
   const uint64_t rem = value % prec;
   return rem >= prec - rem ? value + (prec - rem) : value - rem;
}

static double scale_real_time(double value)
{
   // Convert a time in the current units to femtoseconds
   const double prec = get_time_precision();
   return round(value * time_scale / prec) * prec;
}

static void skip_over_attributes(void)
{
   while (peek() == tATTRBEGIN)
      last_attr = p_attribute_instance();
}

static void optional_attributes(void)
{
   if (peek() == tATTRBEGIN) {
      // If the current token is (* and there is a saved attribute
      // instance from skip_over_attributes() then the attribute must
      // have been placed incorrectly as there were other tokens between
      // the last closing *) and this
      if (last_attr != NULL)
         parse_error(vlog_loc(last_attr), "attribute instance is not "
                     "allowed here");

      do {
         (void)p_attribute_instance();
      } while (peek() == tATTRBEGIN);
   }

   last_attr = NULL;
}

static vlog_node_t dummy_expression(void)
{
   vlog_node_t v = vlog_new(V_NUMBER);
   vlog_set_number(v, number_from_bool(false));
   return v;
}

static vlog_node_t logic_type(void)
{
   vlog_node_t v = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(v, DT_LOGIC);
   return v;
}

static vlog_node_t implicit_type(void)
{
   vlog_node_t v = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(v, DT_IMPLICIT);
   return v;
}

static vlog_node_t make_integer_atom_type(data_type_t dt)
{
   if (atom_types[dt] == NULL) {
      int width;
      switch (dt) {
      case DT_BYTE:     width = 8; break;
      case DT_SHORTINT: width = 16; break;
      case DT_INT:      width = 32; break;
      case DT_LONGINT:  width = 64; break;
      case DT_INTEGER:  width = 32; break;
      case DT_TIME:     width = 64; break;
      default: should_not_reach_here();
      }

      vlog_node_t left = vlog_new(V_NUMBER);
      vlog_set_number(left, number_from_int(width - 1));

      vlog_node_t right = vlog_new(V_NUMBER);
      vlog_set_number(right, number_from_int(0));

      vlog_node_t r = vlog_new(V_DIMENSION);
      vlog_set_subkind(r, V_DIM_PACKED);
      vlog_set_left(r, left);
      vlog_set_right(r, right);

      atom_types[dt] = r;
   }

   vlog_node_t v = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(v, dt);
   vlog_add_range(v, atom_types[dt]);

   vlog_set_loc(v, &state.last_loc);
   return v;
}

static ident_t unique_name(const char *prefix, const loc_t *loc)
{
   ident_t name =
      ident_sprintf("%s#%d#%d", prefix, loc->first_line, loc->first_column);

   // Everything in the expansion of a macro has the same location
   if (unique_names == NULL)
      unique_names = hash_new(64);

   const uintptr_t nth = (uintptr_t)hash_get(unique_names, name) + 1;
   hash_put(unique_names, name, (void *)nth);

   return nth > 1 ? ident_sprintf("%s#%d", istr(name), (int)nth) : name;
}

static ident_t default_label(const char *prefix)
{
   return unique_name(prefix, &state.last_loc);
}

static vlog_gate_kind_t get_gate_kind(token_t tok)
{
   switch (tok) {
   case tAND:      return V_GATE_AND;
   case tNAND:     return V_GATE_NAND;
   case tOR:       return V_GATE_OR;
   case tNOR:      return V_GATE_NOR;
   case tXOR:      return V_GATE_XOR;
   case tXNOR:     return V_GATE_XNOR;
   case tNOT:      return V_GATE_NOT;
   case tNOTIF0:   return V_GATE_NOTIF0;
   case tNOTIF1:   return V_GATE_NOTIF1;
   case tBUF:      return V_GATE_BUF;
   case tBUFIF0:   return V_GATE_BUFIF0;
   case tBUFIF1:   return V_GATE_BUFIF1;
   case tTRAN:     return V_GATE_TRAN;
   case tTRANIF0:  return V_GATE_TRANIF0;
   case tTRANIF1:  return V_GATE_TRANIF1;
   case tRTRAN:    return V_GATE_RTRAN;
   case tRTRANIF0: return V_GATE_RTRANIF0;
   case tRTRANIF1: return V_GATE_RTRANIF1;
   default:        should_not_reach_here();
   }
}

static bool in_port_expression(vlog_node_t expr, ident_t id)
{
   switch (vlog_kind(expr)) {
   case V_REF:
      return vlog_ident(expr) == id;
   case V_BIT_SELECT:
   case V_PART_SELECT:
      return in_port_expression(vlog_value(expr), id);
   case V_CONCAT:
      {
         const int nparams = vlog_params(expr);
         for (int i = 0; i < nparams; i++) {
            if (in_port_expression(vlog_param(expr, i), id))
               return true;
         }
      }
      return false;
   default:
      return false;
   }
}

static void declare_port(vlog_node_t mod, vlog_node_t port)
{
   ident_t id = vlog_ident(port);

   const int nports = vlog_ports(mod);
   bool found = false;
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(mod, i);
      if (vlog_ident(p) == id) {
         vlog_set_ref(p, port);
         found = true;
      }
   }

   for (int i = first_port_expr; !found && i < port_exprs.count; i++) {
      const port_expr_t *pe = &(port_exprs.items[i]);
      found = pe->expr != NULL && in_port_expression(pe->expr, id);
   }

   if (!found) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(port));
      diag_printf(d, "'%s' does not appear in module port list", istr(id));
      diag_hint(d, vlog_loc(mod), "module declaration for '%s'",
                istr(vlog_ident2(mod)));
      diag_emit(d);
   }
}

static vlog_node_t get_data_type(ident_t id)
{
   vlog_node_t v = vlog_symtab_query(symtab, id);
   if (v == NULL) {
      error_at(&state.last_loc, "no data type declaration for %pQ", id);
      return logic_type();
   }
   else if (!is_data_type(v)) {
      diag_t *d = diag_new(DIAG_ERROR, &state.last_loc);
      diag_printf(d, "%pQ is not a data type", id);
      diag_hint(d, vlog_loc(v), "%pQ declared here", id);
      diag_emit(d);

      return logic_type();
   }

   return v;
}

static int scan_queue_type(void)
{
   // Number of tokens in the name if this is the name of one of the
   // built-in classes, see 1800-2023 sections 9.7, 15.3 and 15.4

   if (peek() != tID)
      return 0;

   int ntokens = 1;
   if (peek_scope()) {
      if (!icmp(peek_ident(1), "std") || peek_nth(3) != tID)
         return 0;

      ntokens = 3;
   }

   ident_t id = peek_ident(ntokens);
   if (!icmp(id, "mailbox") && !icmp(id, "semaphore") && !icmp(id, "process"))
      return 0;
   else if (ntokens == 1 && vlog_symtab_query(symtab, id) != NULL)
      return 0;   // Hidden by another declaration

   switch (peek_nth(ntokens + 1)) {
   case tID:
   case tHASH:
   case tLSQUARE:
   case tRPAREN:
   case tCOMMA:
   case tSEMI:
      return ntokens;
   default:
      return 0;
   }
}

static bool scan_queue_declaration(void)
{
   // There could also be a module with this name

   int n = scan_queue_type();
   if (n == 0)
      return false;
   else if (peek_nth(++n) == tHASH) {
      if (peek_nth(++n) != tLPAREN)
         return false;

      for (int depth = 0; n < TOKENQ_SIZE - 3; n++) {
         const token_t tok = peek_nth(n);
         if (tok == tLPAREN)
            depth++;
         else if (tok == tRPAREN && --depth == 0)
            break;
      }

      if (n == TOKENQ_SIZE - 3)
         return true;

      n++;
   }

   return peek_nth(n) == tID && peek_nth(n + 1) != tLPAREN;
}

static vlog_node_t p_queue_type(void)
{
   // [ std :: ] semaphore | [ std :: ] mailbox [ # ( data_type ) ]
   //   | [ std :: ] process

   BEGIN("built-in class type");

   if (scan_queue_type() == 3) {
      consume(tID);
      consume(tSCOPE);
   }

   ident_t id = p_identifier();
   const bool is_mailbox = icmp(id, "mailbox");

   vlog_node_t v = vlog_new(V_DATA_TYPE);
   if (icmp(id, "process"))
      vlog_set_subkind(v, DT_PROCESS);
   else
      vlog_set_subkind(v, is_mailbox ? DT_MAILBOX : DT_SEMAPHORE);

   if (is_mailbox && optional(tHASH)) {
      consume(tLPAREN);
      if (peek() != tRPAREN)
         vlog_set_value(v, p_data_type());
      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool scan_type_identifier(void)
{
   // True if the next tokens are a type name followed by the name of the
   // object being declared as in "t x" or "t [3:0] x"
   assert(peek() == tID);

   if (scan_queue_type())
      return true;

   const int scope = peek_scope();

   switch (peek_nth(scope + 2)) {
   case tID:
      return true;
   case tLSQUARE:
      break;
   default:
      return false;
   }

   vlog_node_t dt = peek_reference();
   if (dt == NULL || !is_data_type(dt))
      return false;

   for (int n = scope + 3, depth = 1; n < TOKENQ_SIZE - 1; n++) {
      switch (peek_nth(n)) {
      case tLSQUARE:
         depth++;
         break;
      case tRSQUARE:
         if (--depth == 0 && peek_nth(n + 1) != tLSQUARE)
            return peek_nth(n + 1) == tID;
         break;
      case tSEMI:
      case tEOF:
         return false;
      default:
         break;
      }
   }

   return true;
}

static bool scan_type_declaration(void)
{
   switch (peek()) {
   case tREG:       case tSTRUCT:   case tUNION:   case tTYPEDEF:
   case tENUM:      case tSVINT:    case tINTEGER: case tSVREAL:
   case tSHORTREAL: case tREALTIME: case tBIT:     case tLOGIC:
   case tSHORTINT:  case tTIME:     case tLONGINT: case tBYTE:
   case tSTRINGK:   case tTYPE:     case tCHANDLE: case tVIRTUAL:
      return true;
   case tID:
      if (scan_queue_type())
         return true;
      else if (peek_nth(2) == tCOLON || peek_nth(2) == tDOT)
         return false;   // Label or block with the same name as a type
      else {
         vlog_node_t dt = peek_reference();
         return dt != NULL && is_data_type(dt);
      }
   default:
      return false;
   }
}

static bool scan_block_item_declaration(void)
{
   if (scan_type_declaration() || scan_let_declaration())
      return true;

   return scan(tLOCALPARAM, tPARAMETER, tCONST, tVAR, tSTATIC, tAUTOMATIC,
               tIMPORT, tEVENT);
}

static bool scan_tf_item_declaration(void)
{
   if (scan_type_declaration() || scan_let_declaration())
      return true;

   return scan(tINPUT, tOUTPUT, tINOUT, tREF, tLOCALPARAM, tPARAMETER, tCONST,
               tVAR, tSTATIC, tAUTOMATIC, tIMPORT, tEVENT);
}

static ident_t p_identifier(void)
{
   if (consume(tID))
      return state.last_lval.ident;
   else
      return error_marker();
}

static void p_external_identifier(ident_t *id, ident_t *ext)
{
   if (consume(tID)) {
      *id = state.last_lval.ident;

      LOCAL_TEXT_BUF tb = tb_new();
      tb_istr(tb, state.last_lval.ident);
      tb_upcase(tb);

      *ext = ident_new(tb_get(tb));
   }
   else
      *id = *ext = error_marker();
}

static ident_t p_system_tf_identifier(void)
{
   if (consume(tSYSTASK))
      return state.last_lval.ident;
   else
      return error_marker();
}

static void attribute_value_cb(vlog_node_t v, void *context)
{
   if (!vlog_has_ref(v))
      return;

   switch (vlog_kind(vlog_ref(v))) {
   case V_VAR_DECL:
   case V_NET_DECL:
   case V_PORT_DECL:
      rule_at(vlog_loc(v), "the value of an attribute should be constant");
      break;
   default:
      break;
   }
}

static void p_attr_spec(void)
{
   // attr_name [ = constant_expression ]

   BEGIN("attribute specification");

   (void)p_identifier();

   if (optional(tEQ))
      vlog_visit_only(p_constant_expression(), attribute_value_cb, NULL,
                      V_REF);
}

static vlog_node_t p_attribute_instance(void)
{
   // (* attr_spec { , attr_spec } *)

   BEGIN("attribute instance");

   consume(tATTRBEGIN);

   vlog_node_t v = vlog_new(V_ATTR_INST);

   do {
      p_attr_spec();
   } while (optional(tCOMMA));

   consume(tATTREND);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static uint64_t p_time_unit(void)
{
   // s | ms | us | ns | ps | fs

   BEGIN("time unit");

   ident_t id = p_identifier();

   for (int j = 0; j < ARRAY_LEN(time_units); j++) {
      if (icmp(id, time_units[j].name))
         return time_units[j].value;
   }

   if (id != error_marker())
      error_at(&state.last_loc, "invalid time unit name %pQ", id);

   return 1;
}

static uint64_t p_unsigned_integer(void)
{
   // decimal_digit { _ | decimal_digit }

   BEGIN("unsigned number");

   if (consume(tUNSNUM)) {
      uint64_t value = 0;
      for (const char *p = state.last_lval.str; *p; p++) {
         if (*p != '_') {
            value *= 10;
            value += (*p - '0');
         }
      }

      free(state.last_lval.str);
      return value;
   }
   else
      return 0;
}

static void p_time_literal(uint64_t *value, uint64_t *scale)
{
   // unsigned_number time_unit | fixed_point_number time_unit

   BEGIN("time literal");

   *value = 1;
   *scale = 1;

   if (!consume(tTIMELIT))
      return;

   *value = 0;

   int ndigits = 0;
   bool fraction = false;
   for (const char *p = state.last_lval.str; *p; p++) {
      if (*p == '_' || isspace_iso88591(*p))
         continue;
      else if (*p == '.')
         fraction = true;
      else if (!isdigit_iso88591(*p)) {
         bool name_valid = false;
         for (int j = 0; j < ARRAY_LEN(time_units); j++) {
            if (strcmp(time_units[j].name, p) == 0) {
               *scale = time_units[j].value;
               name_valid = true;
               break;
            }
         }

         if (!name_valid)
            error_at(&state.last_loc, "invalid time unit name '%s'", p);

         break;
      }
      else {
         *value *= 10;
         *value += (*p - '0');
         ndigits += fraction;
      }
   }

   for (; ndigits > 0; ndigits--) {
      if (*value % 10 == 0)
         *value /= 10;
      else if (*scale >= 10)
         *scale /= 10;
      else
         *value = (*value + 5) / 10;
   }

   free(state.last_lval.str);
}

static uint64_t p_time_value(void)
{
   // Returns the time in femtoseconds rounded to the current precision

   uint64_t value, scale;
   p_time_literal(&value, &scale);

   if (__builtin_mul_overflow(value, scale, &value))
      error_at(&state.last_loc, "time value cannot be represented");

   return round_time(value);
}

static void p_timeunits_declaration(vlog_node_t parent)
{
   // timeunit time_literal [ / time_literal ] ;
   //   | timeprecision time_literal ;
   //   | timeunit time_literal ; timeprecision time_literal ;
   //   | timeprecision time_literal ; timeunit time_literal ;

   BEGIN("time units declaration");

   const uint64_t old_scale = time_scale, old_precision = time_precision;

   const bool is_unit = one_of(tTIMEUNIT, tTIMEPREC) == tTIMEUNIT;

   uint64_t value, scale;
   p_time_literal(&value, &scale);

   bool valid = value == 1 || value == 10 || value == 100;

   if (is_unit) {
      time_scale = value * scale;

      if (optional(tOVER)) {
         p_time_literal(&value, &scale);
         valid &= value == 1 || value == 10 || value == 100;

         time_precision = value * scale;

         if (valid && time_precision > time_scale) {
            error_at(CURRENT_LOC, "the time precision cannot be larger than "
                     "the time unit");
            time_precision = time_scale;
         }
      }
   }
   else
      time_precision = value * scale;

   if (!valid) {
      diag_t *d = diag_new(DIAG_ERROR, CURRENT_LOC);
      diag_printf(d, "invalid order of magnitude in time units declaration");
      diag_hint(d, NULL, "the valid values are 1, 10, and 100");
      diag_emit(d);

      time_scale = old_scale;
      time_precision = old_precision;
   }

   consume(tSEMI);

   if (parent == NULL)
      return;   // In the compilation unit

   if (vlog_kind(parent) == V_MODULE)
      vlog_set_ival(parent, vlog_pack_time_scale(time_scale,
                                                 MIN(time_precision,
                                                     time_scale)));

   if (time_scale == old_scale && time_precision == old_precision)
      return;   // Can be repeated anywhere

   // Ports and parameters are declared in the header
   bool first = vlog_kind(parent) == V_PACKAGE || vlog_stmts(parent) == 0;
   const int ndecls = vlog_decls(parent);
   for (int i = 0; first && i < ndecls; i++) {
      switch (vlog_kind(vlog_decl(parent, i))) {
      case V_PORT_DECL:
      case V_PARAM_DECL:
      case V_IMPORT_DECL:
         break;
      default:
         first = false;
      }
   }

   if (!first)
      error_at(CURRENT_LOC, "the time units must be declared before any "
               "other item");
}

static vlog_node_t p_unsigned_number(void)
{
   // decimal_digit { _ | decimal_digit }

   BEGIN("unsigned number");

   number_t n;
   if (consume(tUNSNUM)) {
      n = number_new(state.last_lval.str, CURRENT_LOC);
      free(state.last_lval.str);
   }
   else
      n = number_from_int(0);

   vlog_node_t v = vlog_new(V_NUMBER);
   vlog_set_number(v, n);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool is_split_number(void)
{
   // True if the next tokens are the size and the value of one number: the
   // lexer cannot join them if one is from the expansion of a macro

   if (peek() != tUNSNUM || peek_nth(2) != tNUMBER)
      return false;

   const char *str =
      state.tokenq[(state.tokenq_tail + 1) & (TOKENQ_SIZE - 1)].lval.str;
   return str[0] == '\'' && strchr("sSbBoOdDhH", str[1]) != NULL;
}

static vlog_node_t p_integral_number(void)
{
   // decimal_number | octal_number | binary_number | hex_number

   BEGIN("integral number");

   if (is_split_number()) {
      consume(tUNSNUM);
      char *size LOCAL = state.last_lval.str;

      consume(tNUMBER);
      char *value LOCAL = state.last_lval.str;

      char *str LOCAL = xasprintf("%s%s", size, value);

      vlog_node_t v = vlog_new(V_NUMBER);
      vlog_set_number(v, number_new(str, CURRENT_LOC));
      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }
   else if (peek() == tUNSNUM)
      return p_unsigned_number();
   else {
      number_t n;
      if (consume(tNUMBER)) {
         n = number_new(state.last_lval.str, &state.last_loc);
         free(state.last_lval.str);
      }
      else
         n = number_from_int(0);

      vlog_node_t v = vlog_new(V_NUMBER);
      vlog_set_number(v, n);
      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }
}

static vlog_node_t p_real_number(void)
{
   // fixed_point_number
   //   | unsigned_number [ . unsigned_number ] exp [ sign ] unsigned_number

   BEGIN("real number");

   consume(tREAL);

   vlog_node_t v = vlog_new(V_REAL);
   vlog_set_dval(v, state.last_lval.real);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_number(void)
{
   // integral_number | real_number

   BEGIN("number");

   if (peek() == tREAL)
      return p_real_number();
   else
      return p_integral_number();
}

static vlog_node_t p_string_literal(void)
{
   // " { Any_ASCII_Characters } "

   BEGIN("string literal");

   number_t n;
   if (consume(tSTRING)) {
      text_buf_t *tb = state.last_lval.text;
      n = number_from_string(tb_get(tb), tb_len(tb));
      tb_free(tb);
   }
   else
      should_not_reach_here();

   vlog_node_t v = vlog_new(V_STRING);
   vlog_set_number(v, n);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_primary_literal(void)
{
   // number | time_literal | unbased_unsized_literal | string_literal

   BEGIN("primary literal");

   switch (peek()) {
   case tNUMBER:
   case tUNSNUM:
   case tREAL:
      return p_number();
   case tSTRING:
      return p_string_literal();
   default:
      one_of(tNUMBER, tUNSNUM, tREAL, tSTRING);
      return dummy_expression();
   }
}

static vlog_node_t p_constant_select(ident_t id)
{
   // [ { . member_identifier constant_bit_select } . member_identifier ]
   //    constant_bit_select [ [ constant_part_select_range ] ]

   EXTEND("constant select");

   // Checked for constant-ness later
   return p_select(id);
}

static vlog_node_t p_constant_expression(void)
{
   // constant_primary | unary_operator { attribute_instance } constant_primary
   //   | constant_expression binary_operator { attribute_instance }
   //       constant_expression
   //   | constant_expression ? { attribute_instance }
   //       constant_expression : constant_expression

   BEGIN("constant expression");

   // Checked for constant-ness later
   return p_expression();
}

static void p_constant_range(vlog_node_t *left, vlog_node_t *right)
{
   // constant_expression : constant_expression

   BEGIN("constant range");

   *left = p_constant_expression();

   consume(tCOLON);

   *right = p_constant_expression();
}

static vlog_node_t p_constant_mintypmax_expression(void)
{
   // constant_expression
   //   | constant_expression : constant_expression : constant_expression

   // Checked for constant-ness later
   return p_mintypmax_expression(NULL);
}

static vlog_node_t p_packed_dimension(void)
{
   // [ constant_range ] | unsized_dimension

   BEGIN("packed dimension");

   consume(tLSQUARE);

   vlog_node_t left, right;
   p_constant_range(&left, &right);

   consume(tRSQUARE);

   vlog_node_t v = vlog_new(V_DIMENSION);
   vlog_set_subkind(v, V_DIM_PACKED);
   vlog_set_left(v, left);
   vlog_set_right(v, right);
   vlog_set_loc(v, CURRENT_LOC);

   return v;
}

static bool scan_associative_dimension(void);
static vlog_node_t p_variable_dimension(void);

static vlog_node_t p_unpacked_dimension(void)
{
   // [ constant_range ] | [ constant_expression ]

   BEGIN("unpacked dimension");

   if (peek_nth(2) == tRSQUARE || peek_nth(2) == tDOLLAR
       || scan_associative_dimension()) {
      p_variable_dimension();
      parse_error(CURRENT_LOC, "sorry, dynamic arrays, queues and associative "
                  "arrays are not supported here");

      vlog_node_t zero = vlog_new(V_NUMBER);
      vlog_set_number(zero, number_from_int(0));
      vlog_set_loc(zero, CURRENT_LOC);

      vlog_node_t v = vlog_new(V_DIMENSION);
      vlog_set_subkind(v, V_DIM_UNPACKED);
      vlog_set_left(v, zero);
      vlog_set_right(v, zero);
      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   consume(tLSQUARE);

   vlog_node_t v = vlog_new(V_DIMENSION);
   vlog_node_t left = p_constant_expression(), right;

   if (optional(tCOLON)) {
      vlog_set_subkind(v, V_DIM_UNPACKED);
      right = p_constant_expression();
   }
   else {
      // Converted to a range when the size is known
      vlog_set_subkind(v, V_DIM_SIZE);
      right = left;

      left = vlog_new(V_NUMBER);
      vlog_set_loc(left, vlog_loc(right));
      vlog_set_number(left, number_from_int(0));
   }

   consume(tRSQUARE);

   vlog_set_left(v, left);
   vlog_set_right(v, right);
   vlog_set_loc(v, CURRENT_LOC);

   return v;
}

static void check_no_unpacked_dims(vlog_node_t dt, const char *what)
{
   if (vlog_has_unpacked_dims(dt))
      parse_error(&state.last_loc, "sorry, unpacked array types are not "
                  "supported for %s", what);
}

static void check_array_elements(vlog_node_t dt, const char *what)
{
   if (vlog_kind(dt) != V_DATA_TYPE || !vlog_is_array(dt))
      return;

   switch (vlog_subkind(dt)) {
   case DT_LOGIC:
   case DT_BIT:
   case DT_REAL:
   case DT_SHORTREAL:
      break;
   default:
      parse_error(&state.last_loc, "sorry, unpacked arrays with elements of "
                  "this type are not supported for %s", what);
      break;
   }
}

static void add_type_dimensions(vlog_node_t v, vlog_node_t dt)
{
   // Dimensions of an unpacked array type follow those of the variable

   while (dt != NULL && vlog_kind(dt) == V_TYPE_DECL) {
      const int nranges = vlog_ranges(dt);
      for (int i = 0; i < nranges; i++)
         vlog_add_range(v, vlog_range(dt, i));

      dt = vlog_type(dt);
   }

   if (vlog_has_dynamic_dims(v))
      vlog_set_type(v, vlog_shape_leaf(vlog_shape_of(v)));
}

static vlog_node_t p_packed_array_of(vlog_node_t elem)
{
   // { packed_dimension }

   if (peek() != tLSQUARE)
      return elem;

   EXTEND("packed dimension");

   vlog_node_t v = vlog_new(V_DATA_TYPE);

   while (peek() == tLSQUARE)
      vlog_add_range(v, p_packed_dimension());

   const bool valid = vlog_make_packed_array(v, elem);

   vlog_set_loc(v, CURRENT_LOC);

   if (!valid)
      parse_error(vlog_loc(v), "packed dimensions cannot be used with "
                  "this type");

   return v;
}

static vlog_node_t p_data_type_or_void(void)
{
   // data_type | void

   BEGIN("data type or void");

   if (optional(tVOID))
      return NULL;
   else
      return p_data_type();
}

static void p_struct_union_member(vlog_node_t v)
{
   // { attribute_instance } [ random_qualifier ] data_type_or_void
   //    list_of_variable_decl_assignments ;

   BEGIN("struct or union member");

   optional_attributes();

   vlog_node_t dt = p_data_type_or_void();
   if (dt == NULL) {
      parse_error(&state.last_loc, "sorry, a void member of a tagged union is "
                  "not supported");
      dt = logic_type();
   }

   const int first = vlog_decls(v);

   do {
      vlog_add_decl(v, p_variable_decl_assignment(dt, V_VAR_DECL, true));
   } while (optional(tCOMMA));

   if (vlog_flags(v) & VLOG_F_PACKED) {
      const int ndecls = vlog_decls(v);
      for (int i = first; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(v, i);
         if (vlog_is_array(d))
            parse_error(vlog_loc(d), "member %pQ of a packed structure cannot "
                        "be an unpacked array", vlog_ident(d));
      }
   }

   consume(tSEMI);
}

static void check_enum_literal(vlog_node_t base, vlog_node_t value)
{
   // See 1800-2023 section 6.19

   if (vlog_kind(base) != V_DATA_TYPE || vlog_has_type(base))
      return;

   const int nranges = vlog_ranges(base);
   for (int i = 0; i < nranges; i++) {
      vlog_node_t r = vlog_range(base, i);
      if (vlog_kind(vlog_left(r)) != V_NUMBER
          || vlog_kind(vlog_right(r)) != V_NUMBER)
         return;   // Not known here
   }

   const unsigned expect = vlog_bits(base);
   const unsigned have = number_width(vlog_number(value));
   if (have != expect)
      rule_at(vlog_loc(value), "the number has %u bits but the base type of "
              "the enumeration has %u", have, expect);
}

static void p_enum_name_declaration(vlog_node_t parent)
{
   // enum_identifier [ [ integral_number [ : integral_number ] ] ]
   //   [ = constant_expression ]

   BEGIN("enum name declaration");

   ident_t id = p_identifier();

   bool has_range = false;
   int64_t left = 0, right = 0;
   if (optional(tLSQUARE)) {
      // Declares a sequence of names with a numeric suffix
      has_range = true;
      right = p_unsigned_integer();

      if (optional(tCOLON)) {
         left = right;
         right = p_unsigned_integer();
      }
      else if (right == 0)
         parse_error(&state.last_loc, "number of enumeration names must be "
                     "positive");
      else
         right--;

      consume(tRSQUARE);

      const int64_t limit = 1 << 16;
      if (llabs(right - left) >= limit) {
         parse_error(CURRENT_LOC, "too many enumeration names");
         right = left;
      }
   }

   vlog_node_t value = NULL;
   if (optional(tEQ)) {
      bool sized = false;
      if (peek() == tNUMBER) {
         const token_t next = peek_nth(2);
         sized = (next == tCOMMA || next == tRBRACE)
            && state.tokenq[state.tokenq_tail].lval.str[0] != '\'';
      }

      value = p_constant_expression();

      if (sized)
         check_enum_literal(vlog_type(parent), value);
   }

   const int step = left <= right ? 1 : -1;
   for (int64_t i = left; i != right + step; i += step) {
      vlog_node_t v = vlog_new(V_ENUM_NAME);
      vlog_set_type(v, parent);
      vlog_set_loc(v, CURRENT_LOC);

      if (has_range)
         vlog_set_ident(v, ident_sprintf("%s%d", istr(id), (int)i));
      else
         vlog_set_ident(v, id);

      if (i == left && value != NULL)
         vlog_set_value(v, value);

      vlog_add_decl(parent, v);

      vlog_node_t class = vlog_symtab_scope_class(symtab), owner;
      if (class != NULL) {
         vlog_node_t prev = vlog_class_member(class, vlog_ident(v), &owner);
         if (prev != NULL && owner == class && vlog_kind(prev) != V_ENUM_NAME) {
            diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
            diag_printf(d, "duplicate declaration of %pQ", vlog_ident(v));
            diag_hint(d, vlog_loc(prev), "%pQ was previously declared here",
                      vlog_ident(v));
            diag_hint(d, vlog_loc(v), "duplicate declaration");
            diag_emit(d);
         }
      }

      vlog_symtab_put(symtab, v);
   }
}

static vlog_node_t p_integer_atom_type(void)
{
   // byte | shortint | int | longint | integer | time

   BEGIN("integer atom type");

   data_type_t dt = DT_BYTE;
   switch (one_of(tBYTE, tSHORTINT, tSVINT, tLONGINT, tINTEGER, tTIME)) {
   case tBYTE:     dt = DT_BYTE; break;
   case tSHORTINT: dt = DT_SHORTINT; break;
   case tSVINT:    dt = DT_INT; break;
   case tLONGINT:  dt = DT_LONGINT; break;
   case tINTEGER:  dt = DT_INTEGER; break;
   case tTIME:     dt = DT_TIME; break;
   }

   return make_integer_atom_type(dt);
}

static vlog_node_t p_integer_vector_type(void)
{
   //  bit | logic | reg

   BEGIN("integer vector type");

   data_type_t dt = DT_LOGIC;
   switch (one_of(tBIT, tLOGIC, tREG)) {
   case tBIT:    dt = DT_BIT; break;
   case tLOGIC:
   case tREG:    dt = DT_LOGIC; break;
   }

   vlog_node_t v = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(v, dt);
   vlog_set_loc(v, &state.last_loc);
   return v;
}

static vlog_node_t p_non_integer_type(void)
{
   // shortreal | real | realtime

   BEGIN("non-integer type");

   data_type_t dt = DT_REAL;
   switch (one_of(tSVREAL, tSHORTREAL, tREALTIME)) {
   case tSVREAL:    dt = DT_REAL; break;
   case tSHORTREAL: dt = DT_SHORTREAL; break;
   case tREALTIME:  dt = DT_REAL; break;   // Synonym for real
   }

   vlog_node_t v = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(v, dt);
   vlog_set_loc(v, &state.last_loc);
   return v;
}

static vlog_node_t p_struct_union(void)
{
   // struct | union [ tagged ]

   BEGIN("struct or union");

   switch (one_of(tSTRUCT, tUNION)) {
   case tUNION:
      {
         vlog_node_t v = vlog_new(V_UNION_DECL);
         optional(tTAGGED);
         return v;
      }
   case tSTRUCT:
   default:
      return vlog_new(V_STRUCT_DECL);
   }
}

static vlog_flags_t p_signing(void)
{
   // signed | unsigned

   BEGIN("signing");

   switch (one_of(tSIGNED, tUNSIGNED)) {
   case tSIGNED: return VLOG_F_SIGNED;
   default: return 0;
   }
}

static vlog_node_t p_enum_base_type(void)
{
   // integer_atom_type [ signing ]
   //   | integer_vector_type [ signing ] [ packed_dimension ]
   //   | type_identifier [ packed_dimension ]

   BEGIN("enum base type");

   switch (peek()) {
   case tBYTE:
   case tSHORTINT:
   case tSVINT:
   case tLONGINT:
   case tINTEGER:
   case tTIME:
      {
         vlog_node_t v = p_integer_atom_type();

         if (scan(tSIGNED, tUNSIGNED))
            vlog_set_flags(v, p_signing());
         else if (vlog_subkind(v) != DT_TIME)
            vlog_set_flags(v, VLOG_F_SIGNED);

         return v;
      }

   case tBIT:
   case tLOGIC:
   case tREG:
      {
         vlog_node_t v = p_integer_vector_type();

         if (scan(tSIGNED, tUNSIGNED))
            vlog_set_flags(v, p_signing());

         if (scan(tLSQUARE))
            vlog_add_range(v, p_packed_dimension());

         return v;
      }

   case tLSQUARE:
      {
         rule_at(&yylloc, "the base type of an enumeration needs a data type "
                 "before the range, logic is used");

         vlog_node_t v = logic_type();
         vlog_add_range(v, p_packed_dimension());
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }

   default:
      return p_packed_array_of(p_type_identifier());
   }
}

static vlog_node_t make_type_match(vlog_node_t left, vlog_node_t right,
                                   bool negate)
{
   vlog_node_t call = vlog_new(V_SYS_FCALL);
   vlog_set_ident(call, ident_new("type"));
   vlog_set_subkind(call, V_SYSTF_TYPE_MATCH);
   vlog_add_param(call, left);
   vlog_add_param(call, right);
   vlog_set_loc(call, &state.last_loc);

   vlog_node_t zero = vlog_new(V_NUMBER);
   vlog_set_number(zero, number_from_int(0));
   vlog_set_loc(zero, &state.last_loc);

   // The result has a single bit
   vlog_node_t v = vlog_new(V_BINARY);
   vlog_set_subkind(v, negate ? V_BINARY_LOG_EQ : V_BINARY_LOG_NEQ);
   vlog_set_left(v, call);
   vlog_set_right(v, zero);
   vlog_set_loc(v, &state.last_loc);
   return v;
}

static vlog_node_t p_type_reference(void)
{
   // type ( expression ) | type ( data_type )

   BEGIN("type reference");

   consume(tTYPE);
   consume(tLPAREN);

   vlog_node_t dt;
   if (scan_type_argument())
      dt = p_data_type();
   else
      dt = vlog_type_of(p_expression());

   consume(tRPAREN);
   return dt;
}

static vlog_node_t p_type_comparison(void)
{
   // type_reference == type_reference | type_reference != type_reference
   //    | type_reference === type_reference
   //    | type_reference !== type_reference

   BEGIN("type comparison");

   vlog_node_t left = p_type_reference();

   bool negate = false;
   switch (one_of(tLOGEQ, tLOGNEQ, tCASEEQ, tCASENEQ)) {
   case tLOGNEQ:
   case tCASENEQ:
      negate = true;
      break;
   default:
      break;
   }

   vlog_node_t right = peek() == tTYPE ? p_type_reference() : NULL;
   if (right == NULL) {
      parse_error(&state.last_loc, "the result of the type operator can only "
                  "be compared with another type operator");
      return p_expression();
   }

   return make_type_match(left, right, negate);
}

static vlog_node_t virtual_member_decl(vlog_node_t d)
{
   // Copy of a declaration in an interface without the initial value or the
   // statements

   const vlog_kind_t kind = vlog_kind(d);

   vlog_node_t v = vlog_new(kind);
   vlog_set_loc(v, vlog_loc(d));
   vlog_set_ident(v, vlog_ident(d));

   if (kind != V_TASK_DECL && vlog_has_type(d))
      vlog_set_type(v, vlog_type(d));

   if (kind == V_NET_DECL)
      vlog_set_subkind(v, vlog_subkind(d));
   else
      vlog_set_flags(v, vlog_flags(d));

   if (kind == V_FUNC_DECL || kind == V_TASK_DECL) {
      if (vlog_has_ident2(d))
         vlog_set_ident2(v, vlog_ident2(d));

      const int nports = vlog_ports(d);
      for (int i = 0; i < nports; i++)
         vlog_add_port(v, vlog_port(d, i));
   }
   else {
      const int nranges = vlog_ranges(d);
      for (int i = 0; i < nranges; i++)
         vlog_add_range(v, vlog_range(d, i));
   }

   return v;
}

static void fold_type_bounds(vlog_node_t type)
{
   // The default value of a type parameter may depend on other parameters

   if (vlog_kind(type) != V_DATA_TYPE)
      return;

   const int nranges = vlog_ranges(type);
   for (int i = 0; i < nranges; i++) {
      vlog_node_t r = vlog_range(type, i);
      const vlog_dimension_kind_t kind = vlog_subkind(r);
      if ((kind != V_DIM_PACKED && kind != V_DIM_UNPACKED)
          || !vlog_is_writable(r))
         continue;

      vlog_node_t bounds[2] = { vlog_left(r), vlog_right(r) };
      for (int j = 0; j < 2; j++) {
         int64_t unused;
         if (vlog_get_const(bounds[j], &unused))
            continue;

         vlog_node_t dt = make_integer_atom_type(DT_INT);
         vlog_set_flags(dt, VLOG_F_SIGNED);

         vlog_node_t p = vlog_new(V_LOCALPARAM);
         vlog_set_loc(p, vlog_loc(bounds[j]));
         vlog_set_ident(p, ident_new("bound"));
         vlog_set_type(p, dt);
         vlog_set_value(p, bounds[j]);

         if (vlog_fold_param(p) != VLOG_PARAM_CONST)
            continue;
         else if (j == 0)
            vlog_set_left(r, vlog_value(p));
         else
            vlog_set_right(r, vlog_value(p));
      }
   }
}

static void specialise_virtual_type(vlog_node_t v, vlog_node_t list)
{
   // The type has its own copies of the declarations in an interface with
   // parameters as their types depend on the values of these

   vlog_node_t iface = vlog_ref(v), mod = iface;

   if (list == NULL) {
      list = vlog_new(V_INST_LIST);
      vlog_set_loc(list, vlog_loc(v));
      vlog_set_ident(list, vlog_ident2(iface));
   }

   const int base_errors = error_count();

   if (vlog_has_type_params(mod))
      mod = vlog_specialise(mod, &list);

   if (error_count() != base_errors)
      return;

   vlog_node_t body = vlog_new_instance(mod, list, vlog_ident(iface));

   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls && error_count() == base_errors; i++) {
      vlog_node_t d = vlog_decl(body, i);
      switch (vlog_kind(d)) {
      case V_LOCALPARAM:
         {
            vlog_node_t p = interface_member(iface, vlog_ident(d));
            if (p != NULL && vlog_kind(p) == V_PARAM_DECL
                && vlog_ranges(d) == 0)
               (void)vlog_fold_param(d);
            vlog_add_decl(v, d);
         }
         break;
      case V_TYPE_DECL:
         {
            vlog_node_t p = interface_member(iface, vlog_ident(d));
            if (p != NULL && vlog_kind(p) == V_TYPE_DECL
                && (vlog_flags(p) & VLOG_F_TYPE_PARAM)) {
               fold_type_bounds(vlog_type(d));
               vlog_add_decl(v, d);
            }
         }
         break;
      case V_NET_DECL:
      case V_VAR_DECL:
      case V_FUNC_DECL:
      case V_TASK_DECL:
         if (vlog_virtual_slot(body, vlog_ident(d)) >= 0)
            vlog_add_decl(v, virtual_member_decl(d));
         break;
      default:
         break;
      }
   }
}

static bool has_parameters(vlog_node_t mod)
{
   const int ndecls = vlog_decls(mod);
   for (int i = 0; i < ndecls; i++) {
      if (vlog_kind(vlog_decl(mod, i)) == V_PARAM_DECL)
         return true;
   }

   return vlog_has_type_params(mod);
}

static vlog_node_t p_virtual_interface_type(void)
{
   // virtual [ interface ] interface_identifier
   //   [ parameter_value_assignment ] [ . modport_identifier ]

   BEGIN("virtual interface type");

   consume(tVIRTUAL);
   optional(tINTERFACE);

   ident_t id = p_identifier();

   vlog_node_t iface = find_unit(id, true);
   if (iface == NULL) {
      diag_t *d = diag_new(DIAG_ERROR, &state.last_loc);
      diag_printf(d, "interface %pQ not found", id);
      diag_hint(d, NULL, "an interface must be analysed before it can be used "
                "in the type of a virtual interface");
      diag_suppress(d, id == error_marker());
      diag_emit(d);
   }

   vlog_node_t list = NULL;
   if (peek() == tHASH) {
      list = vlog_new(V_INST_LIST);
      vlog_set_ident(list, id);
      p_parameter_value_assignment(list);
      vlog_set_loc(list, CURRENT_LOC);
   }

   vlog_node_t v = vlog_new(V_VIRTUAL_TYPE);
   vlog_set_ident(v, iface != NULL ? vlog_ident(iface) : id);

   if (optional(tDOT)) {
      ident_t name = p_identifier();
      vlog_set_ident2(v, name);

      if (iface != NULL) {
         vlog_node_t mp = interface_member(iface, name);
         if (mp == NULL || vlog_kind(mp) != V_MODPORT)
            parse_error(&state.last_loc, "%pQ is not a modport of interface "
                        "%pQ", name, id);
      }
   }

   vlog_set_loc(v, CURRENT_LOC);

   if (iface != NULL) {
      vlog_set_ref(v, iface);

      if (list != NULL || has_parameters(iface))
         specialise_virtual_type(v, list);
   }

   return v;
}

static bool is_virtual(vlog_node_t v)
{
   return v != NULL && vlog_kind(v) == V_VIRTUAL_TYPE;
}

static vlog_node_t instance_value(vlog_node_t mr, vlog_node_t iface,
                                  vlog_node_t modport)
{
   // The name of an instance of an interface where its value is assigned to
   // a virtual interface

   vlog_node_t type = vlog_new(V_VIRTUAL_TYPE);
   vlog_set_loc(type, vlog_loc(mr));

   if (iface != NULL) {
      vlog_set_ident(type, vlog_ident(iface));
      vlog_set_ref(type, iface);
   }
   else
      vlog_set_ident(type, ident_new("interface"));

   if (modport != NULL)
      vlog_set_ident2(type, vlog_ident(modport));

   vlog_node_t d = vlog_new(V_VAR_DECL);
   vlog_set_loc(d, vlog_loc(mr));
   vlog_set_ident(d, vlog_instance_value_name());
   vlog_set_type(d, type);
   vlog_set_flags(d, VLOG_F_CONST);

   vlog_node_t v = vlog_new(V_HIER_REF);
   vlog_set_loc(v, vlog_loc(mr));
   vlog_set_ident(v, vlog_instance_value_name());
   vlog_set_value(v, mr);
   vlog_set_ref(v, d);
   vlog_set_global_flags(v, VLOG_GF_HIER_REF);
   return v;
}

static bool has_interface_type(vlog_node_t d)
{
   // True if an object has a type taken from another interface which is
   // only known during elaboration

   if (vlog_kind(d) == V_TASK_DECL || !vlog_has_type(d))
      return false;

   for (vlog_node_t t = vlog_type(d); t != NULL;
        t = vlog_has_type(t) ? vlog_type(t) : NULL) {
      if (vlog_is_interface_type(t))
         return true;
      else if (vlog_kind(t) != V_TYPE_DECL && vlog_kind(t) != V_DATA_TYPE)
         break;
   }

   return false;
}

static vlog_node_t p_virtual_member(vlog_node_t type, vlog_node_t prefix)
{
   // identifier [ ( list_of_arguments ) ]

   EXTEND("virtual interface member");

   ident_t id = p_identifier();
   vlog_node_t iface = vlog_has_ref(type) ? vlog_ref(type) : NULL;
   vlog_node_t d = NULL;

   if (iface != NULL) {
      vlog_node_t modport = NULL, entry = NULL;
      if (vlog_has_ident2(type))
         entry = vlog_modport_entry(type, id, &modport);

      ident_t name = id;
      if (entry != NULL && vlog_kind(entry) == V_PORT_DECL
          && vlog_has_value(entry)) {
         vlog_node_t value = vlog_value(entry);
         if (vlog_kind(value) == V_REF)
            name = vlog_ident(value);
         else
            parse_error(&state.last_loc, "sorry, an expression in a modport "
                        "cannot be used with a virtual interface");
      }

      vlog_node_t m = interface_member(iface, name);
      d = vlog_virtual_member(type, name);

      if (d == NULL && m != NULL && vlog_kind(m) == V_ENUM_NAME) {
         vlog_node_t v = vlog_new(V_REF);
         vlog_set_ident(v, id);
         vlog_set_ref(v, m);
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
      else if (d == NULL) {
         diag_t *diag = diag_new(DIAG_ERROR, &state.last_loc);
         if (m != NULL)
            diag_printf(diag, "sorry, %pQ cannot be used with a virtual "
                        "interface", id);
         else
            diag_printf(diag, "interface %pQ has no member named %pQ",
                        vlog_ident2(iface), id);
         diag_hint(diag, vlog_loc(m ?: iface), "%pQ declared here",
                   m != NULL ? id : vlog_ident2(iface));
         diag_suppress(diag, id == error_marker());
         diag_emit(diag);
      }
      else if (has_interface_type(d)) {
         diag_t *diag = diag_new(DIAG_ERROR, &state.last_loc);
         diag_printf(diag, "sorry, %pQ cannot be used with a virtual interface "
                     "as its type is taken from another interface", id);
         diag_hint(diag, vlog_loc(m ?: d), "%pQ declared here", id);
         diag_emit(diag);
         d = NULL;
      }
      else if (modport != NULL && entry == NULL
               && vlog_kind(d) != V_LOCALPARAM) {
         diag_t *diag = diag_new(DIAG_ERROR, &state.last_loc);
         diag_printf(diag, "%pQ cannot be used here as it is not in modport "
                     "%pQ of interface %pQ", id, vlog_ident(modport),
                     vlog_ident2(iface));
         diag_hint(diag, vlog_loc(modport), "modport declared here");
         diag_emit(diag);
      }
   }

   if (d == NULL) {
      if (optional(tLPAREN)) {
         for (int depth = 1; depth > 0 && peek() != tEOF; ) {
            const token_t tok = peek();
            skip_token();
            depth += (tok == tLPAREN) - (tok == tRPAREN);
         }
      }

      vlog_node_t v = vlog_new(V_REF);
      vlog_set_ident(v, error_marker());
      vlog_set_loc(v, &state.last_loc);
      vlog_symtab_lookup(symtab, v);
      return v;
   }
   else if (vlog_kind(d) == V_LOCALPARAM) {
      vlog_node_t v = vlog_new(V_REF);
      vlog_set_ident(v, id);
      vlog_set_ref(v, d);
      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   vlog_node_t v = vlog_new(V_HIER_REF);
   vlog_set_ident(v, vlog_ident(d));
   vlog_set_value(v, prefix);
   vlog_set_ref(v, d);
   vlog_set_loc(v, CURRENT_LOC);

   if (vlog_kind(d) != V_FUNC_DECL && vlog_kind(d) != V_TASK_DECL)
      return v;

   vlog_node_t call = p_method_arguments(d, NULL, id);
   vlog_set_value(call, v);
   return call;
}

static void declare_enum_names(vlog_node_t dt)
{
   // The names of an enumeration declared inside a structure belong to the
   // scope which contains the structure, see 1800-2023 section 6.19

   switch (vlog_kind(dt)) {
   case V_ENUM_DECL:
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const int ndecls = vlog_decls(dt);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(dt, i);
            if (vlog_kind(d) == V_ENUM_NAME)
               vlog_symtab_put(symtab, d);
            else
               declare_enum_names(vlog_type(d));
         }
      }
      break;
   case V_DATA_TYPE:
      if (vlog_has_type(dt))
         declare_enum_names(vlog_type(dt));
      break;
   default:
      break;
   }
}

static vlog_node_t p_data_type(void)
{
   // integer_vector_type [ signing ] { packed_dimension }
   //   | integer_atom_type [ signing ] | non_integer_type
   //   | struct_union [ packed [ signing ] ]
   //       { struct_union_member { struct_union_member } } { packed_dimension }
   //   | enum [ enum_base_type ] { enum_name_declaration
   //       { , enum_name_declaration } } { packed_dimension }
   //   | string | chandle
   //   | virtual [ interface ] interface_identifier
   //       [ parameter_value_assignment ] [ . modport_identifier ]
   //   | [ class_scope | package_scope ] type_identifier { packed_dimension }
   //   | class_type | event | ps_covergroup_identifier | type_reference

   BEGIN("data type");

   switch (peek()) {
   case tBIT:
   case tLOGIC:
   case tREG:
      {
         vlog_node_t v = p_integer_vector_type();

         if (scan(tSIGNED, tUNSIGNED))
            vlog_set_flags(v, p_signing());

         while (peek() == tLSQUARE)
            vlog_add_range(v, p_packed_dimension());

         return v;
      }

   case tBYTE:
   case tSHORTINT:
   case tSVINT:
   case tLONGINT:
   case tINTEGER:
   case tTIME:
      {
         vlog_node_t v = p_integer_atom_type();

         if (scan(tSIGNED, tUNSIGNED))
            vlog_set_flags(v, p_signing());
         else if (vlog_subkind(v) != DT_TIME)
            vlog_set_flags(v, VLOG_F_SIGNED);

         return v;
      }

   case tSVREAL:
   case tREALTIME:
   case tSHORTREAL:
      return p_non_integer_type();

   case tSTRUCT:
   case tUNION:
      {
         vlog_node_t v = p_struct_union();

         if (optional(tPACKED)) {
            vlog_set_flags(v, VLOG_F_PACKED);

            if (scan(tSIGNED, tUNSIGNED))
               vlog_set_flags(v, p_signing());
         }

         consume(tLBRACE);

         vlog_symtab_push(symtab, v);

         do {
            p_struct_union_member(v);
         } while (not_at_token(tRBRACE));

         vlog_symtab_pop(symtab);
         declare_enum_names(v);

         consume(tRBRACE);

         vlog_set_loc(v, CURRENT_LOC);
         return p_packed_array_of(v);
      }

   case tENUM:
      {
         consume(tENUM);

         vlog_node_t v = vlog_new(V_ENUM_DECL);

         if (peek() != tLBRACE)
            vlog_set_type(v, p_enum_base_type());
         else {
            vlog_node_t dt = make_integer_atom_type(DT_INT);
            vlog_set_flags(dt, VLOG_F_SIGNED);

            vlog_set_type(v, dt);
         }

         consume(tLBRACE);

         do {
            p_enum_name_declaration(v);
         } while (optional(tCOMMA));

         consume(tRBRACE);

         vlog_set_loc(v, CURRENT_LOC);
         return p_packed_array_of(v);
      }

   case tEVENT:
      {
         consume(tEVENT);

         vlog_node_t v = vlog_new(V_DATA_TYPE);
         vlog_set_subkind(v, DT_EVENT);
         vlog_set_loc(v, &state.last_loc);

         return v;
      }

   case tID:
      if (scan_queue_type())
         return p_queue_type();
      else {
         vlog_node_t v = p_type_identifier();
         if (is_class(v))
            return v;

         return p_packed_array_of(v);
      }

   case tTYPE:
      return p_type_reference();

   case tSTRINGK:
      {
         consume(tSTRINGK);

         vlog_node_t v = vlog_new(V_DATA_TYPE);
         vlog_set_subkind(v, DT_STRING);
         vlog_set_loc(v, &state.last_loc);

         return v;
      }

   case tCHANDLE:
      {
         consume(tCHANDLE);

         vlog_node_t v = vlog_new(V_DATA_TYPE);
         vlog_set_subkind(v, DT_CHANDLE);
         vlog_set_loc(v, &state.last_loc);

         return v;
      }

   case tVIRTUAL:
      return p_virtual_interface_type();

   default:
      one_of(tBIT, tLOGIC, tREG, tBYTE, tSHORTINT, tSVINT, tLONGINT, tINTEGER,
             tTIME, tSVREAL, tREALTIME, tSHORTREAL, tSTRUCT, tUNION, tENUM,
             tEVENT, tID, tSTRINGK, tTYPE);
      return logic_type();
   }
}

static vlog_node_t p_implicit_data_type(void)
{
   // [ signing ] { packed_dimension }

   BEGIN("implicit data type");

   vlog_node_t v = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(v, DT_IMPLICIT);

   if (scan(tSIGNED, tUNSIGNED))
      vlog_set_flags(v, p_signing());

   while (peek() == tLSQUARE)
      vlog_add_range(v, p_packed_dimension());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_data_type_or_implicit(void)
{
   // data_type | implicit_data_type

   BEGIN("data type or implicit");

   switch (peek()) {
   case tID:
      if (scan_type_identifier())
         return p_data_type();
      else
         return p_implicit_data_type();
      break;
   case tREG:
   case tSTRUCT:
   case tUNION:
   case tENUM:
   case tSVINT:
   case tINTEGER:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tTIME:
   case tLOGIC:
   case tBIT:
   case tSHORTINT:
   case tLONGINT:
   case tBYTE:
   case tEVENT:
   case tSTRINGK:
   case tCHANDLE:
   case tTYPE:
   case tVIRTUAL:
      return p_data_type();
   default:
      return p_implicit_data_type();
   }
}

static bool scan_net_type(void)
{
   return scan(tSUPPLY0, tSUPPLY1, tTRI, tTRIAND, tTRIOR, tTRIREG,
               tTRI0, tTRI1, tUWIRE, tWIRE, tWAND, tWOR);
}

static void p_net_port_type(vlog_net_kind_t *kind, vlog_node_t *dt)
{
   // [ net_type ] data_type_or_implicit | net_type_identifier
   //   | interconnect implicit_data_type

   BEGIN("net port type");

   if (scan_net_type())
      *kind = p_net_type();
   else
      *kind = V_NET_WIRE;

   *dt = p_data_type_or_implicit();
}

static vlog_node_t p_var_data_type(void)
{
   // data_type | var data_type_or_implicit

   BEGIN("var data type");

   if (optional(tVAR))
      return p_data_type_or_implicit();

   return p_data_type();
}

static vlog_node_t p_variable_port_type(bool *is_var)
{
   // var_data_type

   BEGIN("variable port type");

   *is_var = peek() == tVAR;

   return p_var_data_type();
}

static void p_list_of_port_identifiers(vlog_node_t mod, v_port_kind_t kind,
                                       vlog_net_kind_t net,
                                       vlog_node_t datatype)
{
   // port_identifier { unpacked_dimension }
   //    { , port_identifier { unpacked_dimension } }

   BEGIN("list of port identifiers");

   do {
      ident_t id, ext;
      p_external_identifier(&id, &ext);

      vlog_node_t v = vlog_new(V_PORT_DECL);
      vlog_set_subkind(v, kind);
      vlog_set_ident(v, id);
      vlog_set_ident2(v, ext);
      vlog_set_type(v, datatype);
      vlog_set_loc(v, &state.last_loc);

      while (peek() == tLSQUARE)
         vlog_add_range(v, p_unpacked_dimension());

      add_type_dimensions(v, datatype);

      vlog_add_decl(mod, v);
      vlog_symtab_put(symtab, v);

      if (net != V_NET_NONE)
         add_port_net(mod, v, net);

      declare_port(mod, v);
   } while (optional(tCOMMA));
}

static void add_default_port_net(vlog_node_t mod, vlog_node_t port)
{
   // A port without a net type or data type is a net of the default type,
   // see 1800-2023 section 23.2.2.3

   if (implicit_kind != V_NET_NONE) {
      if (implicit_kind != V_NET_WIRE)
         add_port_net(mod, port, implicit_kind);
   }
   else {
      diag_t *d = pedantic_diag(vlog_loc(port));
      if (d == NULL)
         return;

      diag_printf(d, "port %pQ must have an explicit net type or data type "
                  "with `default_nettype none", vlog_ident(port));
      diag_hint(d, vlog_loc(port), "write %s wire %s",
                vlog_subkind(port) == V_PORT_INPUT ? "input"
                : vlog_subkind(port) == V_PORT_OUTPUT ? "output" : "inout",
                istr(vlog_ident(port)));
      diag_emit(d);
   }
}

static void add_port_var(vlog_node_t mod, vlog_node_t port)
{
   // The port is a variable even if its data type can be used for a net

   vlog_node_t v = vlog_new(V_VAR_DECL);
   vlog_set_ident(v, vlog_ident(port));
   vlog_set_type(v, vlog_type(port));
   vlog_set_loc(v, vlog_loc(port));

   const int nranges = vlog_ranges(port);
   for (int i = 0; i < nranges; i++)
      vlog_add_range(v, vlog_range(port, i));

   if (vlog_has_value(port) && vlog_subkind(port) != V_PORT_INPUT)
      vlog_set_value(v, vlog_value(port));

   vlog_set_ref(port, v);
   vlog_add_decl(mod, v);
}

static void p_list_of_variable_port_identifiers(vlog_node_t mod,
                                                v_port_kind_t kind,
                                                vlog_node_t datatype,
                                                bool is_var)
{
   // port_identifier { variable_dimension } [ = constant_expression ]
   //   { , port_identifier { variable_dimension } [ = constant_expression ] }

   BEGIN("list of variable port identifiers");

   do {
      ident_t id, ext;
      p_external_identifier(&id, &ext);

      vlog_node_t v = vlog_new(V_PORT_DECL);
      vlog_set_subkind(v, kind);
      vlog_set_ident(v, id);
      vlog_set_ident2(v, ext);
      vlog_set_type(v, datatype);
      vlog_set_loc(v, &state.last_loc);

      while (peek() == tLSQUARE)
         vlog_add_range(v, p_unpacked_dimension());

      add_type_dimensions(v, datatype);

      if (optional(tEQ))
         vlog_set_value(v, p_constant_expression());

      vlog_add_decl(mod, v);
      vlog_symtab_put(symtab, v);

      if (is_var)
         add_port_var(mod, v);

      declare_port(mod, v);
   } while (optional(tCOMMA));
}

static void p_inout_declaration(vlog_node_t mod)
{
   // inout net_port_type list_of_port_identifiers

   BEGIN("inout declaration");

   consume(tINOUT);

   const bool is_net = scan_net_type();

   vlog_node_t dt;
   vlog_net_kind_t kind;
   p_net_port_type(&kind, &dt);

   if (!is_net || (kind == V_NET_WIRE && implicit_kind == V_NET_WIRE))
      kind = V_NET_NONE;   // May have a separate declaration

   p_list_of_port_identifiers(mod, V_PORT_INOUT, kind, dt);
}

static void p_input_declaration(vlog_node_t mod)
{
   // input net_port_type list_of_port_identifiers
   //   | input variable_port_type list_of_variable_identifiers

   BEGIN("input declaration");

   consume(tINPUT);

   const bool is_net = scan_net_type();

   vlog_node_t dt;
   vlog_net_kind_t kind;
   switch (peek()) {
   case tREG:
   case tVAR:
      {
         bool is_var;
         dt = p_variable_port_type(&is_var);
         p_list_of_variable_port_identifiers(mod, V_PORT_INPUT, dt, is_var);
      }
      break;
   default:
      p_net_port_type(&kind, &dt);

      if (!is_net || (kind == V_NET_WIRE && implicit_kind == V_NET_WIRE))
         kind = V_NET_NONE;   // May have a separate declaration

      p_list_of_port_identifiers(mod, V_PORT_INPUT, kind, dt);
      break;
   }
}

static void p_output_declaration(vlog_node_t mod)
{
   // output net_port_type list_of_port_identifiers
   //   | output variable_port_type list_of_variable_port_identifiers

   BEGIN("output declaration");

   consume(tOUTPUT);

   switch (peek()) {
   case tREG:
   case tVAR:
      {
         bool is_var;
         vlog_node_t dt = p_variable_port_type(&is_var);
         p_list_of_variable_port_identifiers(mod, V_PORT_OUTPUT, dt, is_var);
      }
      break;
   default:
      {
         const bool is_net = scan_net_type();

         vlog_node_t dt;
         vlog_net_kind_t kind;
         p_net_port_type(&kind, &dt);

         if (!is_net || (kind == V_NET_WIRE && implicit_kind == V_NET_WIRE))
            kind = V_NET_NONE;   // May have a separate declaration

         p_list_of_port_identifiers(mod, V_PORT_OUTPUT, kind, dt);
      }
      break;
   }
}

static void p_port_declaration(vlog_node_t mod)
{
   // { attribute_instance } inout_declaration
   //   | { attribute_instance } input_declaration
   //   | { attribute_instance } output_declaration
   //   | { attribute_instance } ref_declaration
   //   | { attribute_instance } interface_port_declaration

   BEGIN("port declaration");

   switch (peek()) {
   case tINOUT: p_inout_declaration(mod); break;
   case tINPUT: p_input_declaration(mod); break;
   case tOUTPUT: p_output_declaration(mod); break;
   default: should_not_reach_here();
   }
}

static void p_net_port_header(v_port_kind_t *dir, vlog_net_kind_t *net,
                              bool *is_net, bool *is_var, vlog_node_t *dt)
{
   // [ port_direction ] net_port_type | [ port_direction ] variable_port_type

   BEGIN("net port header");

   if (optional(tINPUT))
      *dir = V_PORT_INPUT;
   else if (optional(tINOUT))
      *dir = V_PORT_INOUT;
   else if (optional(tOUTPUT))
      *dir = V_PORT_OUTPUT;

   if (peek() == tVAR) {
      *is_net = false;
      *dt = p_variable_port_type(is_var);
      return;
   }

   *is_var = false;
   *is_net = scan_net_type();

   p_net_port_type(net, dt);
}

static void add_charge(vlog_node_t mod, vlog_node_t net,
                       vlog_strength_t strength)
{
   // A trireg net keeps its last value when it is not driven: the net
   // drives itself with the strength of the charge, see 1800-2023 section
   // 6.6.4

   if (vlog_ranges(net) > 0) {
      error_at(vlog_loc(net), "sorry, arrays of trireg nets are not "
               "supported");
      return;
   }

   const loc_t *loc = vlog_loc(net);

   vlog_node_t refs[2];
   for (int i = 0; i < 2; i++) {
      refs[i] = vlog_new(V_REF);
      vlog_set_loc(refs[i], loc);
      vlog_set_ident(refs[i], vlog_ident(net));
      vlog_set_ref(refs[i], net);
   }

   // Changes z to x which is the value of a net that was never driven
   vlog_node_t zero = vlog_new(V_NUMBER);
   vlog_set_loc(zero, loc);
   vlog_set_number(zero, number_from_int(0));

   vlog_node_t value = vlog_new(V_BINARY);
   vlog_set_loc(value, loc);
   vlog_set_subkind(value, V_BINARY_OR);
   vlog_set_left(value, refs[1]);
   vlog_set_right(value, zero);

   vlog_node_t s = vlog_new(V_STRENGTH);
   vlog_set_loc(s, loc);
   vlog_set_subkind(s, MAKE_STRENGTH(strength, strength));

   vlog_node_t a = vlog_new(V_ASSIGN);
   vlog_set_loc(a, loc);
   vlog_set_ident(a, ident_prefix(vlog_ident(net), ident_new("charge"), '#'));
   vlog_add_param(a, s);
   vlog_set_target(a, refs[0]);
   vlog_set_value(a, value);

   vlog_add_stmt(mod, a);
}

static void add_port_net(vlog_node_t mod, vlog_node_t port,
                         vlog_net_kind_t kind)
{
   // The port is a net of this kind even if it has a data type

   vlog_node_t v = vlog_new(V_NET_DECL);
   vlog_set_subkind(v, kind);
   vlog_set_ident(v, vlog_ident(port));
   vlog_set_type(v, vlog_type(port));
   vlog_set_loc(v, vlog_loc(port));

   const int nranges = vlog_ranges(port);
   for (int i = 0; i < nranges; i++)
      vlog_add_range(v, vlog_range(port, i));

   if (vlog_has_value(port) && vlog_subkind(port) != V_PORT_INPUT)
      vlog_set_value(v, vlog_value(port));

   vlog_set_ref(port, v);
   vlog_add_decl(mod, v);

   if (kind == V_NET_TRIREG)
      add_charge(mod, v, V_STRENGTH_MEDIUM);
}

static void p_part_select_range(vlog_node_t ps)
{
   // constant_expression : constant_expression
   //   | expression +: constant_expression
   //   | expression -: constant_expression

   BEGIN("part select range");

   vlog_range_kind_t kind = V_RANGE_CONST;
   switch (one_of(tCOLON, tINDEXPOS, tINDEXNEG)) {
   case tINDEXPOS: kind = V_RANGE_POS; break;
   case tINDEXNEG: kind = V_RANGE_NEG; break;
   }

   vlog_set_subkind(ps, kind);
   vlog_set_right(ps, p_constant_expression());
}

static bool scan_hier_select(void)
{
   // True if the next tokens are a constant bit select followed by a
   // dot as in "gen[2].x": only looks within the token lookahead
   assert(peek() == tLSQUARE);

   for (int n = 2, depth = 1; n < TOKENQ_SIZE - 1; n++) {
      switch (peek_nth(n)) {
      case tLSQUARE:
         depth++;
         break;
      case tRSQUARE:
         if (--depth == 0)
            return peek_nth(n + 1) == tDOT;
         break;
      case tSEMI:
      case tEOF:
         return false;
      default:
         break;
      }
   }

   return false;
}

static vlog_node_t p_hierarchical_identifier(ident_t id)
{
   // [ $root . ] { identifier constant_bit_select . } identifier

   EXTEND("hierarchical identifier");

   if (id == NULL)
      id = p_identifier();

   vlog_node_t mr = vlog_new(V_MOD_REF);
   vlog_set_ident(mr, id);
   vlog_set_loc(mr, CURRENT_LOC);

   vlog_node_t d = vlog_symtab_query(symtab, id);
   if (d == NULL || !is_data_type(d))
      vlog_symtab_lookup(symtab, mr);

   if (optional(tLSQUARE)) {
      vlog_add_param(mr, p_constant_expression());
      consume(tRSQUARE);
   }

   vlog_node_t iface = NULL, member = NULL;
   if (vlog_has_ref(mr))
      iface = interface_of(vlog_ref(mr));

   ident_t suffix;
   for (;;) {
      consume(tDOT);

      suffix = p_identifier();

      if (iface != NULL) {
         member = interface_member(iface, suffix);
         iface = NULL;
      }

      if (member != NULL)
         break;
      else if (peek() != tDOT && peek() != tLSQUARE)
         break;
      else if (peek() == tLSQUARE && !scan_hier_select())
         break;

      vlog_node_t next = vlog_new(V_MOD_REF);
      vlog_set_ident(next, suffix);
      vlog_set_loc(next, &state.last_loc);
      vlog_set_value(next, mr);

      if (optional(tLSQUARE)) {
         vlog_add_param(next, p_constant_expression());
         consume(tRSQUARE);
      }

      mr = next;
   };

   if (vlog_has_value(mr) && suffix == ident_new("triggered")
       && vlog_params(mr) == 0) {
      // Method of a named event in another scope
      vlog_node_t event = vlog_new(V_HIER_REF);
      vlog_set_value(event, vlog_value(mr));
      vlog_set_ident(event, vlog_ident(mr));
      vlog_set_loc(event, vlog_loc(mr));

      vlog_node_t call = vlog_new(V_METHOD_CALL);
      vlog_set_ident(call, suffix);
      vlog_set_value(call, event);
      vlog_set_subkind(call, V_METHOD_EVENT_TRIGGERED);
      vlog_set_loc(call, CURRENT_LOC);

      if (optional(tLPAREN))
         consume(tRPAREN);

      vlog_set_global_flags(event, VLOG_GF_HIER_REF);
      return call;
   }

   if (member != NULL && vlog_kind(member) == V_ENUM_NAME
       && vlog_has_value(member)
       && vlog_kind(vlog_value(member)) == V_NUMBER) {
      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_ident(ref, suffix);
      vlog_set_ref(ref, member);
      vlog_set_loc(ref, CURRENT_LOC);
      return ref;
   }

   vlog_node_t v = vlog_new(V_HIER_REF);
   vlog_set_value(v, mr);
   vlog_set_ident(v, suffix);
   vlog_set_loc(v, CURRENT_LOC);

   if (member != NULL) {
      // Has the type in the declaration of the interface until it is
      // bound to an instance during elaboration
      switch (vlog_kind(member)) {
      case V_NET_DECL:
      case V_VAR_DECL:
      case V_PORT_DECL:
      case V_PARAM_DECL:
      case V_LOCALPARAM:
      case V_ENUM_NAME:
         vlog_set_ref(v, member);
         break;
      default:
         break;
      }
   }

   vlog_set_global_flags(v, VLOG_GF_HIER_REF);
   return v;
}

static vlog_node_t p_instance_reference(ident_t id)
{
   // Interface instance or port connected to an interface port
   //   interface_identifier [ constant_expression | constant_range ]

   EXTEND("instance reference");

   vlog_node_t mr = vlog_new(V_MOD_REF);
   vlog_set_ident(mr, id);
   vlog_set_loc(mr, CURRENT_LOC);
   vlog_symtab_lookup(symtab, mr);

   if (optional(tLSQUARE)) {
      vlog_node_t left = p_constant_expression();
      vlog_add_param(mr, left);

      if (scan(tCOLON, tINDEXPOS, tINDEXNEG)) {
         // Part of an array of instances: the first and the last index
         const token_t tok = one_of(tCOLON, tINDEXPOS, tINDEXNEG);
         vlog_node_t right = p_constant_expression();

         if (tok != tCOLON) {
            vlog_node_t one = vlog_new(V_NUMBER);
            vlog_set_loc(one, CURRENT_LOC);
            vlog_set_number(one, number_from_int(1));

            vlog_node_t end = vlog_new(V_BINARY);
            vlog_set_loc(end, CURRENT_LOC);
            vlog_set_subkind(end, tok == tINDEXPOS
                             ? V_BINARY_PLUS : V_BINARY_MINUS);
            vlog_set_left(end, left);
            vlog_set_right(end, right);

            vlog_node_t last = vlog_new(V_BINARY);
            vlog_set_loc(last, CURRENT_LOC);
            vlog_set_subkind(last, tok == tINDEXPOS
                             ? V_BINARY_MINUS : V_BINARY_PLUS);
            vlog_set_left(last, end);
            vlog_set_right(last, one);

            vlog_add_param(mr, last);
            vlog_add_param(mr, one);   // In the order of the declaration
         }
         else
            vlog_add_param(mr, right);
      }

      consume(tRSQUARE);
      vlog_set_loc(mr, CURRENT_LOC);
   }

   return mr;
}

static bool is_index_method(vlog_method_t method)
{
   switch (method) {
   case V_METHOD_ARRAY_UNIQUE_INDEX:
   case V_METHOD_ARRAY_FIND_INDEX:
   case V_METHOD_ARRAY_FIND_FIRST_INDEX:
   case V_METHOD_ARRAY_FIND_LAST_INDEX:
      return true;
   default:
      return false;
   }
}

static bool has_iterator(vlog_method_t method)
{
   // True for the methods in 1800-2023 section 7.12

   return method >= V_METHOD_ARRAY_SUM && method <= V_METHOD_ARRAY_SHUFFLE;
}

static bool find_assoc_method(vlog_node_t v, ident_t id, int *nargs)
{
   // Methods of associative arrays, see 1800-2023 section 7.9

   static const struct {
      const char    *name;
      vlog_method_t  method;
      int            nargs;
   } methods[] = {
      { "num",    V_METHOD_ARRAY_SIZE,   0 },
      { "exists", V_METHOD_ASSOC_EXISTS, 1 },
      { "first",  V_METHOD_ASSOC_FIRST,  1 },
      { "last",   V_METHOD_ASSOC_LAST,   1 },
      { "next",   V_METHOD_ASSOC_NEXT,   1 },
      { "prev",   V_METHOD_ASSOC_PREV,   1 },
   };

   for (int i = 0; i < ARRAY_LEN(methods); i++) {
      if (ident_new(methods[i].name) == id) {
         vlog_set_subkind(v, methods[i].method);
         *nargs = methods[i].nargs;
         return true;
      }
   }

   return false;
}

static void check_assoc_method(vlog_node_t v, vlog_node_t key)
{
   // Some methods do not make sense for an associative array or need to
   // know the type of the index

   switch (vlog_subkind(v)) {
   case V_METHOD_ARRAY_REVERSE:
   case V_METHOD_ARRAY_SORT:
   case V_METHOD_ARRAY_RSORT:
   case V_METHOD_ARRAY_SHUFFLE:
      parse_error(CURRENT_LOC, "method %pQ cannot be used with an "
                  "associative array", vlog_ident(v));
      vlog_set_subkind(v, V_METHOD_USER);
      break;
   case V_METHOD_ASSOC_FIRST:
   case V_METHOD_ASSOC_LAST:
   case V_METHOD_ASSOC_NEXT:
   case V_METHOD_ASSOC_PREV:
   case V_METHOD_ARRAY_UNIQUE_INDEX:
   case V_METHOD_ARRAY_FIND_INDEX:
   case V_METHOD_ARRAY_FIND_FIRST_INDEX:
   case V_METHOD_ARRAY_FIND_LAST_INDEX:
      if (!vlog_has_type(key)) {
         parse_error(CURRENT_LOC, "method %pQ cannot be used with an "
                     "associative array which has a wildcard index",
                     vlog_ident(v));
         vlog_set_subkind(v, V_METHOD_USER);
      }
      break;
   case V_METHOD_ARRAY_DELETE:
      if (vlog_params(v) > 0)
         vlog_set_subkind(v, V_METHOD_ASSOC_DELETE);
      break;
   default:
      break;
   }
}

static vlog_node_t p_array_method_name(vlog_node_t array)
{
   // method_identifier | and | or | xor | unique

   static const struct {
      const char    *name;
      vlog_method_t  method;
      int            min, max;
      bool           queue;
   } methods[] = {
      { "size",             V_METHOD_ARRAY_SIZE,             0, 0 },
      { "delete",           V_METHOD_ARRAY_DELETE,           0, 1 },
      { "push_back",        V_METHOD_ARRAY_PUSH_BACK,        1, 1, true },
      { "push_front",       V_METHOD_ARRAY_PUSH_FRONT,       1, 1, true },
      { "pop_back",         V_METHOD_ARRAY_POP_BACK,         0, 0, true },
      { "pop_front",        V_METHOD_ARRAY_POP_FRONT,        0, 0, true },
      { "insert",           V_METHOD_ARRAY_INSERT,           2, 2, true },
      { "sum",              V_METHOD_ARRAY_SUM,              0, 1 },
      { "product",          V_METHOD_ARRAY_PRODUCT,          0, 1 },
      { "min",              V_METHOD_ARRAY_MIN,              0, 1 },
      { "max",              V_METHOD_ARRAY_MAX,              0, 1 },
      { "unique_index",     V_METHOD_ARRAY_UNIQUE_INDEX,     0, 1 },
      { "find",             V_METHOD_ARRAY_FIND,             0, 1 },
      { "find_index",       V_METHOD_ARRAY_FIND_INDEX,       0, 1 },
      { "find_first",       V_METHOD_ARRAY_FIND_FIRST,       0, 1 },
      { "find_first_index", V_METHOD_ARRAY_FIND_FIRST_INDEX, 0, 1 },
      { "find_last",        V_METHOD_ARRAY_FIND_LAST,        0, 1 },
      { "find_last_index",  V_METHOD_ARRAY_FIND_LAST_INDEX,  0, 1 },
      { "reverse",          V_METHOD_ARRAY_REVERSE,          0, 0 },
      { "sort",             V_METHOD_ARRAY_SORT,             0, 1 },
      { "rsort",            V_METHOD_ARRAY_RSORT,            0, 1 },
      { "shuffle",          V_METHOD_ARRAY_SHUFFLE,          0, 0 },
   };

   vlog_node_t v = vlog_new(V_ARRAY_METHOD);
   vlog_set_value(v, array);
   vlog_set_subkind(v, V_METHOD_USER);

   int min = 0, max = 1;
   bool need_queue = false;
   vlog_node_t key = vlog_assoc_dim(array);

   switch (peek()) {
   case tAND:
      consume(tAND);
      vlog_set_ident(v, ident_new("and"));
      vlog_set_subkind(v, V_METHOD_ARRAY_AND);
      break;
   case tOR:
      consume(tOR);
      vlog_set_ident(v, ident_new("or"));
      vlog_set_subkind(v, V_METHOD_ARRAY_OR);
      break;
   case tXOR:
      consume(tXOR);
      vlog_set_ident(v, ident_new("xor"));
      vlog_set_subkind(v, V_METHOD_ARRAY_XOR);
      break;
   case tUNIQUE:
      consume(tUNIQUE);
      vlog_set_ident(v, ident_new("unique"));
      vlog_set_subkind(v, V_METHOD_ARRAY_UNIQUE);
      break;
   default:
      {
         ident_t id = p_identifier();
         vlog_set_ident(v, id);

         if (key != NULL && find_assoc_method(v, id, &max)) {
            min = max;
            break;
         }

         for (int i = 0; i < ARRAY_LEN(methods); i++) {
            if (ident_new(methods[i].name) == id) {
               vlog_set_subkind(v, methods[i].method);
               min = methods[i].min;
               max = methods[i].max;
               need_queue = methods[i].queue;
               break;
            }
         }

         if (vlog_subkind(v) == V_METHOD_USER)
            parse_error(&state.last_loc, "an array has no method named %pQ",
                        id);
      }
      break;
   }

   const vlog_shape_t shape = vlog_shape_of(array);
   vlog_node_t dim = vlog_shape_dynamic(shape) ? vlog_shape_dim(shape, 0) : NULL;
   const bool is_queue =
      shape.slice || (dim != NULL && vlog_subkind(dim) == V_DIM_QUEUE);

   if (need_queue && !is_queue) {
      parse_error(&state.last_loc, "method %pQ can only be used with a queue",
                  vlog_ident(v));
      vlog_set_subkind(v, V_METHOD_USER);
   }

   vlog_node_t elem = vlog_array_elem_type(array);
   int nparams = 0;

   if (optional(tLPAREN)) {
      while (peek() != tRPAREN) {
         if (has_iterator(vlog_subkind(v))) {
            // Name of the iterator
            vlog_node_t ref = vlog_new(V_REF);
            vlog_set_ident(ref, p_identifier());
            vlog_set_loc(ref, &state.last_loc);
            vlog_add_param(v, ref);
         }
         else {
            const bool is_insert = vlog_subkind(v) == V_METHOD_ARRAY_INSERT;
            const bool is_index = key != NULL || (is_insert && nparams == 0);
            vlog_add_param(v, p_pattern_or_expression(is_index ? NULL : elem));
         }

         nparams++;

         if (!optional(tCOMMA))
            break;
      }

      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);

   if (vlog_subkind(v) == V_METHOD_USER)
      ;
   else if (nparams < min || nparams > max) {
      parse_error(CURRENT_LOC, "expected %d argument%s for method %pQ but "
                  "have %d", nparams < min ? min : max,
                  (nparams < min ? min : max) == 1 ? "" : "s", vlog_ident(v),
                  nparams);
      vlog_set_subkind(v, V_METHOD_USER);
   }
   else if (key != NULL)
      check_assoc_method(v, key);
   else if (vlog_subkind(v) == V_METHOD_ARRAY_DELETE && nparams > 0) {
      if (is_queue)
         vlog_set_subkind(v, V_METHOD_ARRAY_REMOVE);
      else {
         parse_error(CURRENT_LOC, "method %pQ of a dynamic array does not "
                     "have arguments", vlog_ident(v));
         vlog_set_subkind(v, V_METHOD_USER);
      }
   }
   else if (dim == NULL && !is_queue) {
      switch (vlog_subkind(v)) {
      case V_METHOD_ARRAY_SIZE:
      case V_METHOD_ARRAY_DELETE:
         parse_error(CURRENT_LOC, "an array of fixed size has no method named "
                     "%pQ", vlog_ident(v));
         vlog_set_subkind(v, V_METHOD_USER);
         break;
      default:
         break;
      }
   }

   return v;
}

static vlog_node_t int_type(void)
{
   vlog_node_t dt = make_integer_atom_type(DT_INT);
   vlog_set_flags(dt, VLOG_F_SIGNED);
   return dt;
}

static vlog_node_t array_index_type(vlog_node_t array)
{
   vlog_node_t key = vlog_assoc_dim(array);
   return key != NULL && vlog_has_type(key) ? vlog_type(key) : int_type();
}

static vlog_node_t p_array_method(vlog_node_t array)
{
   // array_method_name { attribute_instance } [ ( list_of_arguments ) ]
   //    [ with ( expression ) ]

   EXTEND("array method call");

   vlog_node_t v = p_array_method_name(array);
   const vlog_method_t method = vlog_subkind(v);

   if (method == V_METHOD_ARRAY_SIZE) {
      vlog_node_t size = vlog_new(V_SYS_FCALL);
      vlog_set_ident(size, ident_new("$size"));
      vlog_set_subkind(size, V_SYSTF_SIZE);
      vlog_add_param(size, array);
      vlog_set_loc(size, CURRENT_LOC);
      return size;
   }

   ident_t item = ident_new("item");
   if (has_iterator(method) && vlog_params(v) == 1) {
      item = vlog_ident(vlog_param(v, 0));

      vlog_node_t call = vlog_new(V_ARRAY_METHOD);
      vlog_set_value(call, array);
      vlog_set_ident(call, vlog_ident(v));
      vlog_set_subkind(call, method);
      vlog_set_loc(call, vlog_loc(v));
      v = call;
   }

   vlog_node_t elem = vlog_array_elem_type(array);

   if (peek() == tWITH) {
      consume(tWITH);

      switch (method) {
      case V_METHOD_ARRAY_REVERSE:
      case V_METHOD_ARRAY_SHUFFLE:
         parse_error(&state.last_loc, "method %pQ cannot have a with clause",
                     vlog_ident(v));
         break;
      default:
         if (method != V_METHOD_USER && !has_iterator(method))
            parse_error(&state.last_loc, "method %pQ cannot have a with "
                        "clause", vlog_ident(v));
         break;
      }

      // Variables for the element and its index
      vlog_node_t d = vlog_new(V_LOCAL_DECL);
      vlog_set_ident(d, item);
      vlog_set_flags(d, VLOG_F_AUTOMATIC);
      vlog_set_loc(d, CURRENT_LOC);
      vlog_set_type(d, elem ?: logic_type());

      if (elem != NULL)
         vlog_expand_dimensions(d);

      vlog_add_decl(v, d);

      vlog_node_t index = vlog_new(V_LOCAL_DECL);
      vlog_set_ident(index, ident_new("index"));
      vlog_set_flags(index, VLOG_F_AUTOMATIC);
      vlog_set_loc(index, CURRENT_LOC);
      vlog_set_type(index, array_index_type(array));
      vlog_add_decl(v, index);

      vlog_symtab_push(symtab, v);
      vlog_symtab_put(symtab, d);

      with_clause_t clause = { .outer = with_clause, .method = v };
      with_clause = &clause;

      consume(tLPAREN);
      vlog_set_left(v, p_expression());
      consume(tRPAREN);

      with_clause = clause.outer;
      vlog_symtab_pop(symtab);
   }
   else {
      switch (method) {
      case V_METHOD_ARRAY_FIND:
      case V_METHOD_ARRAY_FIND_INDEX:
      case V_METHOD_ARRAY_FIND_FIRST:
      case V_METHOD_ARRAY_FIND_FIRST_INDEX:
      case V_METHOD_ARRAY_FIND_LAST:
      case V_METHOD_ARRAY_FIND_LAST_INDEX:
         parse_error(CURRENT_LOC, "method %pQ must have a with clause",
                     vlog_ident(v));
         vlog_set_subkind(v, V_METHOD_USER);
         break;
      default:
         break;
      }
   }

   if (elem == NULL)
      ;
   else if (is_index_method(method)) {
      const vlog_shape_t s = { .decl = array_index_type(array) };
      vlog_set_type(v, vlog_queue_type(s, CURRENT_LOC));
   }
   else {
      switch (method) {
      case V_METHOD_ASSOC_EXISTS:
      case V_METHOD_ASSOC_FIRST:
      case V_METHOD_ASSOC_LAST:
      case V_METHOD_ASSOC_NEXT:
      case V_METHOD_ASSOC_PREV:
         vlog_set_type(v, int_type());
         break;
      case V_METHOD_ARRAY_POP_BACK:
      case V_METHOD_ARRAY_POP_FRONT:
         vlog_set_type(v, elem);
         break;
      case V_METHOD_ARRAY_SUM:
      case V_METHOD_ARRAY_PRODUCT:
      case V_METHOD_ARRAY_AND:
      case V_METHOD_ARRAY_OR:
      case V_METHOD_ARRAY_XOR:
         if (!vlog_has_left(v))
            vlog_set_type(v, elem);
         break;
      case V_METHOD_ARRAY_MIN:
      case V_METHOD_ARRAY_MAX:
      case V_METHOD_ARRAY_UNIQUE:
      case V_METHOD_ARRAY_FIND:
      case V_METHOD_ARRAY_FIND_FIRST:
      case V_METHOD_ARRAY_FIND_LAST:
         {
            const vlog_shape_t s = { .decl = elem };
            vlog_set_type(v, vlog_queue_type(s, CURRENT_LOC));
         }
         break;
      default:
         break;
      }
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_iterator_index(vlog_node_t prefix)
{
   // iterator . index [ ( [ dimension ] ) ]

   vlog_node_t index = NULL;
   if (vlog_kind(prefix) == V_REF && vlog_has_ref(prefix)
       && peek() == tID && peek_ident(1) == ident_new("index")) {
      // May be inside the clause of another method
      for (with_clause_t *w = with_clause; w != NULL && index == NULL;
           w = w->outer) {
         if (vlog_decl(w->method, 0) != vlog_ref(prefix))
            continue;

         index = vlog_decl(w->method, 1);

         vlog_node_t key = vlog_assoc_dim(vlog_value(w->method));
         if (key != NULL && !vlog_has_type(key))
            parse_error(&state.last_loc, "the index of an associative array "
                        "with a wildcard index cannot be used here");
      }
   }

   if (index == NULL)
      return NULL;

   EXTEND("iterator index");

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, p_identifier());
   vlog_set_ref(v, index);

   if (optional(tLPAREN)) {
      if (peek() != tRPAREN) {
         int64_t nth;
         vlog_node_t dim = p_expression();
         if (!vlog_get_const(dim, &nth) || nth != 1)
            parse_error(vlog_loc(dim), "sorry, only the index of the first "
                        "dimension is supported");
      }
      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t static_variable_ref(vlog_node_t tf, ident_t id)
{
   // Hierarchical name of a variable in a static task or function or in a
   // named block: see 1800-2023 section 23.6.  The variable is stored in the enclosing
   // module so that processes can wait for it.

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_loc(v, CURRENT_LOC);
   vlog_set_ident(v, id);

   const size_t len = ident_len(id);
   const int ndecls = vlog_decls(tf);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(tf, i);
      const vlog_kind_t kind = vlog_kind(d);
      if (kind != V_LOCAL_DECL && kind != V_VAR_DECL)
         continue;

      ident_t name = vlog_ident(d);
      if (name != id && !(kind == V_VAR_DECL && ident_len(name) > len
                          && ident_starts_with(name, id)
                          && ident_char(name, len) == '#'))
         continue;

      if (vlog_flags(d) & VLOG_F_AUTOMATIC) {
         parse_error(CURRENT_LOC, "automatic variable %pQ cannot be "
                     "referenced by a hierarchical name", id);
         return v;
      }

      if (kind == V_LOCAL_DECL) {
         vlog_node_t scope = vlog_symtab_declaring_scope(symtab, tf);
         if (scope == NULL || vlog_has_value(d))
            break;

         vlog_change_kind(d, V_VAR_DECL);
         vlog_set_ident(d, unique_name(istr(id), vlog_loc(d)));
         vlog_add_decl(scope, d);
      }

      vlog_set_ref(v, d);
      return v;
   }

   parse_error(CURRENT_LOC, "sorry, cannot reference %pQ in %pQ by a "
               "hierarchical name", id, vlog_ident(tf));
   return v;
}

static vlog_node_t p_member_select(vlog_node_t prefix)
{
   // { . member_identifier }

   if (peek() != tDOT)
      return prefix;

   EXTEND("select");

   while (optional(tDOT)) {
      if (vlog_kind(prefix) == V_REF && vlog_has_ref(prefix)) {
         vlog_node_t d = vlog_ref(prefix);
         if (vlog_kind(d) == V_TASK_DECL || vlog_kind(d) == V_SEQ_BLOCK
             || vlog_kind(d) == V_FORK
             || (vlog_kind(d) == V_FUNC_DECL
                 && !vlog_symtab_inside(symtab, d))) {
            prefix = static_variable_ref(d, p_identifier());
            continue;
         }
      }

      vlog_node_t index = p_iterator_index(prefix);
      if (index != NULL) {
         prefix = index;
         continue;
      }

      if (vlog_is_dynamic(prefix) || vlog_unpacked_dims(prefix) > 0) {
         prefix = p_array_method(prefix);
         continue;
      }

      vlog_node_t type = vlog_get_type(prefix);

      if (vlog_is_event_member(prefix)
          && icmp(peek_ident(1), "triggered")) {
         vlog_node_t call = vlog_new(V_METHOD_CALL);
         vlog_set_ident(call, p_identifier());
         vlog_set_value(call, prefix);
         vlog_set_subkind(call, V_METHOD_EVENT_TRIGGERED);

         if (optional(tLPAREN))
            consume(tRPAREN);

         vlog_set_loc(call, CURRENT_LOC);

         prefix = call;
         continue;
      }

      if (is_class(type)) {
         prefix = p_class_member(type, prefix);
         continue;
      }

      if (is_virtual(type)) {
         prefix = p_virtual_member(type, prefix);
         continue;
      }

      const bool is_event = type != NULL && vlog_kind(type) == V_DATA_TYPE
         && vlog_subkind(type) == DT_EVENT;

      if (is_event || vlog_is_string(prefix)
          || (type != NULL && vlog_kind(type) == V_ENUM_DECL)
          || peek_nth(2) == tLPAREN || vlog_is_queue(prefix)) {
         vlog_node_t call = vlog_new(V_METHOD_CALL);
         vlog_set_value(call, prefix);

         p_method_call_body(call);

         vlog_set_loc(call, CURRENT_LOC);

         vlog_symtab_lookup(symtab, call);

         prefix = call;
         continue;
      }

      vlog_node_t ref = vlog_new(V_MEMBER_REF);
      vlog_set_ident(ref, p_identifier());
      vlog_set_value(ref, prefix);
      vlog_set_loc(ref, CURRENT_LOC);

      vlog_symtab_lookup(symtab, ref);

      prefix = ref;
   }

   return prefix;
}

static vlog_node_t p_index_select(vlog_node_t prefix)
{
   // { [ expression ] } [ [ part_select_range ] ]

   EXTEND("select");

   if (peek() != tLSQUARE)
      return prefix;

   switch (peek_nth(2)) {
   case tTIMES:
   case tPLUS:
      return prefix;  // Repetition in property
   default:
      break;
   }

   consume(tLSQUARE);

   do {
      vlog_node_t save_prefix = index_prefix;
      index_prefix = prefix;

      vlog_node_t expr = p_expression();
      if (scan(tCOLON, tINDEXPOS, tINDEXNEG)) {
         vlog_node_t ps = vlog_new(V_PART_SELECT);
         vlog_set_left(ps, expr);
         vlog_set_value(ps, prefix);

         p_part_select_range(ps);

         consume(tRSQUARE);

         index_prefix = save_prefix;

         vlog_set_loc(ps, CURRENT_LOC);

         if (vlog_is_dynamic(ps))
            return p_member_select(ps);

         return ps;
      }

      index_prefix = save_prefix;

      if (vlog_kind(prefix) == V_BIT_SELECT)
         vlog_add_param(prefix, expr);
      else {
         vlog_node_t bs = vlog_new(V_BIT_SELECT);
         vlog_set_loc(bs, CURRENT_LOC);
         vlog_set_value(bs, prefix);
         vlog_add_param(bs, expr);

         prefix = bs;
      }

      consume(tRSQUARE);

      prefix = p_member_select(prefix);
   } while (optional(tLSQUARE));

   return prefix;
}

static void check_not_subroutine_name(vlog_node_t v)
{
   // The name of a function is a variable only inside that function,
   // everywhere else a call needs the parentheses: see 1800-2023 section
   // A.8.2 and footnote 42

   if (vlog_kind(v) != V_REF || !vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) == V_TASK_DECL)
      parse_error(vlog_loc(v), "task %pQ does not have a value",
                  vlog_ident(d));
   else if (vlog_kind(d) == V_FUNC_DECL && vlog_has_type(d)
            && !vlog_symtab_inside(symtab, d))
      parse_error(vlog_loc(v), "function %pQ must be called with parentheses",
                  vlog_ident(d));
}

static vlog_node_t p_package_scoped_select(void)
{
   // package_scope identifier select

   BEGIN("select");

   vlog_node_t d = p_package_scoped_identifier(), v = NULL;

   if (d != NULL && is_object_property(d))
      v = member_of_this(d, vlog_ident(d), "this");

   if (v == NULL) {
      v = vlog_new(V_REF);
      vlog_set_ident(v, d != NULL ? vlog_ident(d) : error_marker());
      vlog_set_loc(v, CURRENT_LOC);

      if (d != NULL)
         vlog_set_ref(v, d);
      else
         vlog_symtab_lookup(symtab, v);
   }

   vlog_node_t prefix = p_member_select(v);
   check_not_subroutine_name(prefix);

   return p_index_select(prefix);
}

static vlog_node_t p_select(ident_t id)
{
   // [ { . member_identifier bit_select } . member_identifier ]
   //    { [ expression ] } [ [ part_select_range ] ]

   EXTEND("select");

   vlog_node_t d = vlog_symtab_query(symtab, id), prefix;
   if (is_instance(d)) {
      vlog_node_t iface = plain_instance ? NULL : interface_of(d);

      if (peek() != tDOT && (peek() != tLSQUARE || !scan_hier_select())) {
         vlog_node_t mr = p_instance_reference(id);

         int prec;
         const bool plain = plain_instance && !peek_binary_operator(&prec);
         if (!plain)
            iface = interface_of(d);

         if (vlog_params(mr) < 2
             && (iface != NULL || (!plain
                                   && vlog_kind(d) == V_INTERFACE_PORT)))
            return instance_value(mr, iface, NULL);
         return mr;
      }

      prefix = p_hierarchical_identifier(id);

      if (iface != NULL && vlog_kind(prefix) == V_HIER_REF
          && !vlog_has_ref(prefix) && !vlog_has_value(vlog_value(prefix))) {
         vlog_node_t m = interface_member(iface, vlog_ident(prefix));
         if (m != NULL && vlog_kind(m) == V_MODPORT)
            return instance_value(vlog_value(prefix), iface, m);
      }

      if (vlog_kind(prefix) == V_HIER_REF && vlog_has_ref(prefix))
         prefix = p_member_select(prefix);
   }
   else if (peek() == tDOT
            && (d == NULL || (is_data_type(d)
                              && !vlog_symtab_declaring_scope(symtab, d)))) {
      // Assume this is a hierarchical reference to a later instance or to
      // a block with the same name as a type
      prefix = p_hierarchical_identifier(id);
   }
   else if (d == NULL && peek() == tLSQUARE && scan_hier_select()) {
      // Reference into a loop generate block
      prefix = p_hierarchical_identifier(id);
   }
   else {
      prefix = p_member_select(make_reference(id));
      check_not_subroutine_name(prefix);
   }

   return p_index_select(prefix);
}

static vlog_node_t call_target(vlog_node_t call)
{
   // The subroutine if it is declared before the call: its ports give the
   // types of assignment patterns

   switch (vlog_kind(call)) {
   case V_USER_FCALL:
   case V_USER_TCALL:
      break;
   default:
      return NULL;
   }

   vlog_node_t d = NULL;
   if (vlog_has_ref(call))
      d = vlog_ref(call);
   else if (!vlog_has_ident(call))
      return NULL;   // Constructor of a base class with an error
   else if (!vlog_has_value(call))
      d = vlog_symtab_query(symtab, vlog_ident(call));
   else {
      // Subroutine in an interface
      vlog_node_t href = vlog_value(call), iface = NULL;
      vlog_node_t mr = vlog_has_value(href) ? vlog_value(href) : NULL;
      if (mr != NULL && !vlog_has_value(mr) && vlog_has_ref(mr))
         iface = interface_of(vlog_ref(mr));

      if (iface != NULL)
         d = interface_member(iface, vlog_ident(call));
   }

   if (d == NULL)
      return NULL;

   switch (vlog_kind(d)) {
   case V_FUNC_DECL:
   case V_TASK_DECL:
      return d;
   default:
      return NULL;
   }
}

static bool has_format_string(ident_t name)
{
   static const char *const names[] = {
      "$display", "$write", "$strobe", "$monitor", "$sformat", "$sformatf",
      "$swrite", "$info", "$warning", "$error", "$fatal", "$fdisplay",
      "$fwrite", "$fstrobe", "$fmonitor", "$psprintf",
   };

   for (int i = 0; i < ARRAY_LEN(names); i++) {
      if (icmp(name, names[i]))
         return true;
   }

   return false;
}

static void scan_format_string(vlog_node_t v, text_buf_t *specs)
{
   // Store the letter of each format specifier which has an argument

   number_t n = vlog_number(v);
   tb_rewind(specs);

   bool percent = false;
   for (int i = number_width(n) / 8 - 1; i >= 0; i--) {
      const char ch = number_byte(n, i);
      if (!percent)
         percent = ch == '%';
      else if (isdigit_iso88591(ch) || ch == '-' || ch == '.')
         continue;
      else {
         if (ch != '%' && ch != 'm' && ch != 'M')
            tb_append(specs, ch);

         percent = false;
      }
   }
}

static vlog_node_t format_as_pattern(vlog_node_t value)
{
   vlog_node_t dt = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(dt, DT_STRING);
   vlog_set_loc(dt, vlog_loc(value));

   vlog_node_t v = vlog_new(V_CAST);
   vlog_set_subkind(v, V_CAST_PATTERN);
   vlog_set_type(v, dt);
   vlog_set_value(v, value);
   vlog_set_loc(v, vlog_loc(value));
   return v;
}

static void p_list_of_arguments(vlog_node_t call)
{
   // [ expression ] { , [ expression ] } { , . identifier ( [ expression ] ) }
   //    | . identifier ( [ expression ] ) { , . identifier ( [ expression ] ) }

   BEGIN("list of arguments");

   if (peek() == tRPAREN)
      return;

   vlog_node_t sub = call_target(call);

   LOCAL_TEXT_BUF specs = tb_new();
   const vlog_kind_t kind = vlog_kind(call);
   const bool formatted = (kind == V_SYS_TCALL || kind == V_SYS_FCALL)
      && has_format_string(vlog_ident(call));
   int nspec = 0;

   // The name of an instance is not a value in a call like $dumpvars
   const bool save_plain = plain_instance;
   plain_instance = (kind == V_SYS_TCALL || kind == V_SYS_FCALL)
      && !icmp(vlog_ident(call), "$cast");

   do {
      if (peek() == tCOMMA || peek() == tRPAREN) {
         vlog_node_t v = vlog_new(V_EMPTY);
         vlog_set_loc(v, &state.last_loc);
         vlog_add_param(call, v);

         if (nspec < tb_len(specs))
            nspec++;
      }
      else if (optional(tDOT)) {
         vlog_node_t v = vlog_new(V_PORT_CONN);
         vlog_set_ident(v, p_identifier());

         consume(tLPAREN);

         if (peek() != tRPAREN) {
            vlog_node_t port = NULL;
            const int nports = sub != NULL ? vlog_ports(sub) : 0;
            for (int i = 0; i < nports && port == NULL; i++) {
               vlog_node_t p = vlog_port(sub, i);
               if (vlog_has_ident(p) && vlog_ident(p) == vlog_ident(v))
                  port = p;
            }

            vlog_set_value(v, p_pattern_or_expression(port));
         }

         consume(tRPAREN);

         vlog_set_loc(v, &state.last_loc);
         vlog_add_param(call, v);
      }
      else {
         const int nth = vlog_params(call);
         vlog_node_t port = NULL;
         if (sub != NULL && nth < vlog_ports(sub))
            port = vlog_port(sub, nth);

         vlog_node_t v = p_pattern_or_expression(port);

         if (nspec < tb_len(specs)) {
            const char spec = tb_get(specs)[nspec++];
            if (spec == 'p' || spec == 'P')
               v = format_as_pattern(v);
         }
         else if (formatted && vlog_kind(v) == V_STRING) {
            scan_format_string(v, specs);
            nspec = 0;
         }

         vlog_add_param(call, v);
      }
   } while (optional(tCOMMA));

   plain_instance = save_plain;
}

static vlog_node_t p_scope_name(void)
{
   // The name of a module instance or variable is stored as a string as it
   // is resolved by the system task

   BEGIN("hierarchical name");

   LOCAL_TEXT_BUF tb = tb_new();
   tb_istr(tb, p_identifier());

   for (;;) {
      if (optional(tDOT)) {
         tb_append(tb, '.');
         tb_istr(tb, p_identifier());
      }
      else if (optional(tLSQUARE)) {
         vlog_node_t index = p_expression();
         consume(tRSQUARE);

         if (vlog_kind(index) == V_NUMBER)
            tb_printf(tb, "[%"PRIi64"]", number_integer(vlog_number(index)));
         else
            parse_error(vlog_loc(index), "index must be a number");
      }
      else
         break;
   }

   vlog_node_t v = vlog_new(V_STRING);
   vlog_set_number(v, number_from_string(tb_get(tb), tb_len(tb)));
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_scope_arguments(vlog_node_t call, int nexprs)
{
   // [ expression ] { , hierarchical_identifier }

   BEGIN("list of scopes or variables");

   if (peek() == tRPAREN)
      return;

   for (int i = 0; i == 0 || optional(tCOMMA); i++)
      vlog_add_param(call, i < nexprs ? p_expression() : p_scope_name());
}

static void p_sdf_annotate_arguments(vlog_node_t call)
{
   // sdf_file [ , [ module_instance ] [ , [ config_file ] [ , [ log_file ]
   //   [ , [ mtm_spec ] [ , [ scale_factors ] [ , [ scale_type ] ] ] ] ] ] ]
   //
   // See IEEE 1800-2023 section 32.9

   BEGIN("arguments of $sdf_annotate");

   vlog_set_global_flags(call, VLOG_GF_SDF);

   for (int i = 0; i == 0 || optional(tCOMMA); i++) {
      if (peek() == tCOMMA || peek() == tRPAREN) {
         vlog_node_t empty = vlog_new(V_STRING);
         vlog_set_number(empty, number_from_string("", 0));
         vlog_set_loc(empty, CURRENT_LOC);
         vlog_add_param(call, empty);
      }
      else
         vlog_add_param(call, i == 1 ? p_scope_name() : p_expression());
   }
}

static token_t peek_after_type_reference(void)
{
   // The token after the closing parenthesis of a type operator

   if (peek_nth(2) != tLPAREN)
      return tEOF;

   for (int n = 3, depth = 1; n < TOKENQ_SIZE - 1; n++) {
      const token_t tok = peek_nth(n);
      if (tok == tLPAREN)
         depth++;
      else if (tok == tRPAREN && --depth == 0)
         return peek_nth(n + 1);
      else if (tok == tEOF)
         break;
   }

   return tEOF;
}

static bool scan_type_argument(void)
{
   // True if the next tokens are a data type rather than an expression
   switch (peek()) {
   case tBIT:
   case tLOGIC:
   case tREG:
   case tBYTE:
   case tSHORTINT:
   case tSVINT:
   case tLONGINT:
   case tINTEGER:
   case tTIME:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tSTRINGK:
   case tCHANDLE:
      return peek_nth(2) != tTICK;
   case tVIRTUAL:
   case tSTRUCT:
   case tUNION:
   case tENUM:
      return true;
   case tTYPE:
      switch (peek_after_type_reference()) {
      case tTICK:
      case tLOGEQ:
      case tLOGNEQ:
      case tCASEEQ:
      case tCASENEQ:
         return false;
      default:
         return true;
      }
   case tID:
      if (scan_queue_type())
         return true;
      else if (peek_nth(peek_scope() + 2) != tTICK) {
         vlog_node_t dt = peek_reference();
         return dt != NULL && is_data_type(dt);
      }
      // Fall-through
   default:
      return false;
   }
}

////////////////////////////////////////////////////////////////////////////////
// Assertions which are checked during simulation
//
// The tokens of each concurrent assertion are stored while its end is
// searched and are parsed again at the end of the module or generate block
// when all names are known.  Instances of named properties and sequences are
// replaced by their tokens first.  An assertion which contains anything that
// is not supported is only counted and does not cause an error.

static tokenq_t copy_token(const tokenq_t *t)
{
   tokenq_t new = *t;
   switch (t->token) {
   case tUNSNUM:
   case tNUMBER:
   case tTIMELIT:
      new.lval.str = xstrdup(t->lval.str);
      break;
   case tSTRING:
      new.lval.text = tb_new();
      tb_catn(new.lval.text, tb_get(t->lval.text), tb_len(t->lval.text));
      break;
   default:
      break;
   }

   return new;
}

static void free_tokens(token_list_t *list, unsigned first)
{
   for (unsigned i = first; i < list->count; i++) {
      tokenq_t *t = AREF(*list, i);
      switch (t->token) {
      case tUNSNUM:
      case tNUMBER:
      case tTIMELIT:
         free(t->lval.str);
         break;
      case tSTRING:
         tb_free(t->lval.text);
         break;
      default:
         break;
      }
   }

   if (first == 0)
      ACLEAR(*list);
   else
      ATRIM(*list, first);
}

static token_t recording_yylex(void)
{
   extern yylval_t yylval;

   tokenq_t new = { .token = processed_yylex() };
   new.lval = yylval;
   new.loc  = yylloc;

   APUSH(*recording, copy_token(&new));
   return new.token;
}

static unsigned queued_tokens(void)
{
   return (state.tokenq_head - state.tokenq_tail) & (TOKENQ_SIZE - 1);
}

static void start_recording(token_list_t *list)
{
   // Copy the following tokens to the list

   assert(recording == NULL);
   recording = list;

   const unsigned count = queued_tokens();
   for (unsigned i = 0; i < count; i++) {
      const int pos = (state.tokenq_tail + i) & (TOKENQ_SIZE - 1);
      APUSH(*list, copy_token(&(state.tokenq[pos])));
   }

   state.lex_fn = recording_yylex;
}

static void stop_recording(void)
{
   const unsigned count = queued_tokens();
   if (recording->count > 0) {
      assert(count <= recording->count);
      const unsigned keep = recording->count - count;
      free_tokens(recording, keep);
   }

   recording = NULL;
   state.lex_fn = processed_yylex;
}

static token_t replay_yylex(void)
{
   extern yylval_t yylval;

   const unsigned pos = replay_pos++;
   if (pos >= replay->count) {
      yylloc = replay_loc;
      return tEOF;
   }

   tokenq_t t = copy_token(AREF(*replay, pos));

   yylval = t.lval;
   yylloc = replay_loc = t.loc;
   return t.token;
}

__attribute__((format(printf, 1, 2)))
static void not_checked(const char *fmt, ...)
{
   // Remember why the assertion cannot be checked

   if (check_reason != NULL)
      return;

   va_list ap;
   va_start(ap, fmt);
   check_reason = xvasprintf(fmt, ap);
   va_end(ap);
}

static void replay_diag_cb(diag_t *d, void *context)
{
   const bool is_error = diag_get_level(d) >= DIAG_ERROR;
   diag_suppress(d, true);

   if (!is_error)
      return;

   // Remove the usual prefix
   const char *text = diag_get_text(d);
   if (strncmp(text, "sorry, ", 7) == 0)
      text += 7;

   // The list of the tokens which are possible is not useful here
   const char *end = strstr(text, " while parsing ");
   if (end != NULL)
      not_checked("%.*s", (int)(end - text), text);
   else
      not_checked("%s", text);
}

static bool replay_tokens(token_list_t *list, void (*fn)(void *), void *arg)
{
   // Call a function of the parser with the tokens in the list.  Returns
   // false if there was an error.

   if (check_reason != NULL)
      return false;

   parse_state_t *save_state LOCAL = xmalloc(sizeof(parse_state_t));
   *save_state = state;
   token_list_t *save_replay = replay;
   const unsigned save_pos = replay_pos;
   const loc_t save_loc = yylloc, save_replay_loc = replay_loc;

   state.lex_fn      = replay_yylex;
   state.error_fn    = NULL;
   state.n_correct   = RECOVER_THRESH;
   state.tokenq_head = state.tokenq_tail = 0;
   state.nopt_hist   = 0;

   replay     = list;
   replay_pos = 0;

   if (list->count > 0)
      state.start_loc = state.last_loc = replay_loc = AGET(*list, 0).loc;

   (*fn)(arg);

   while (queued_tokens() > 0)
      skip_token();

   state       = *save_state;
   replay      = save_replay;
   replay_pos  = save_pos;
   replay_loc  = save_replay_loc;
   yylloc      = save_loc;

   return check_reason == NULL;
}

static void add_check_item(check_item_t new)
{
   new.scope = vlog_symtab_static_scope(symtab);

   if (new.scope != NULL && vlog_kind(new.scope) == V_PACKAGE) {
      new.package = vlog_ident(new.scope);
      new.package_name = vlog_ident2(new.scope);
   }

   if (new.package != NULL) {
      // The package may have been analysed before
      for (int i = 0; i < package_items.count; i++) {
         check_item_t *it = AREF(package_items, i);
         if (it->package == new.package && it->name == new.name) {
            free_tokens(&(it->ports), 0);
            free_tokens(&(it->body), 0);
            *it = new;
            return;
         }
      }

      APUSH(package_items, new);
   }
   else
      APUSH(check_items, new);
}

static const check_item_t *find_default_item(check_item_kind_t kind)
{
   // The innermost declaration: this also applies to nested modules and to
   // generate blocks, see 1800-2023 section 14.12

   for (int i = check_items.count - 1; i >= 0; i--) {
      const check_item_t *it = AREF(check_items, i);
      if (it->kind == kind)
         return it;
   }

   return NULL;
}

static const check_item_t *find_check_item(const check_item_t *owner,
                                           ident_t package, ident_t name)
{
   // The name is used in the declaration of the owner if there is one

   if (package == NULL && owner != NULL && owner->package != NULL)
      package = owner->package_name;

   if (package == NULL) {
      bool visible = owner == NULL;
      for (int i = check_items.count - 1; i >= 0; i--) {
         const check_item_t *it = AREF(check_items, i);
         visible = visible || it == owner || it->scope == owner->scope;
         if (visible && it->name == name && it->kind <= CHECK_ITEM_CLOCKING)
            return it;
      }
   }

   for (int i = 0; i < package_items.count; i++) {
      const check_item_t *it = AREF(package_items, i);
      if (it->name != name)
         continue;

      vlog_node_t pack = find_package(it->package_name);
      if (pack == NULL || vlog_ident(pack) != it->package)
         continue;
      else if (package == NULL ? vlog_symtab_imported(symtab, pack)
               : package == it->package_name)
         return it;
   }

   return NULL;
}

static unsigned skip_brackets(const token_list_t *list, unsigned pos)
{
   // Position after the bracket which matches the one at this position or
   // the end of the list if there is none

   int depth = 0;
   for (; pos < list->count; pos++) {
      switch (AGET(*list, pos).token) {
      case tLPAREN:
      case tLSQUARE:
      case tLBRACE:
         depth++;
         break;
      case tRPAREN:
      case tRSQUARE:
      case tRBRACE:
         if (--depth == 0)
            return pos + 1;
         break;
      default:
         break;
      }
   }

   return pos;
}

static unsigned find_comma(const token_list_t *list, unsigned pos, unsigned end)
{
   while (pos < end) {
      switch (AGET(*list, pos).token) {
      case tCOMMA:
         return pos;
      case tLPAREN:
      case tLSQUARE:
      case tLBRACE:
         pos = skip_brackets(list, pos);
         break;
      default:
         pos++;
         break;
      }
   }

   return end;
}

static void copy_tokens(token_list_t *out, const token_list_t *in,
                        unsigned first, unsigned last)
{
   for (unsigned i = first; i < last; i++)
      APUSH(*out, copy_token(AREF(*in, i)));
}

static vlog_node_t make_number(int value, const loc_t *loc)
{
   vlog_node_t v = vlog_new(V_NUMBER);
   vlog_set_number(v, number_from_int(value));
   vlog_set_loc(v, loc);
   return v;
}

static void put_token(token_list_t *out, token_t tok, const loc_t *loc)
{
   tokenq_t new = { .token = tok, .loc = *loc };
   APUSH(*out, new);
}

static bool is_sampled_value_function(ident_t name)
{
   // See 1800-2023 section 16.9

   static const char *const names[] = {
      "$sampled", "$rose", "$fell", "$stable", "$changed", "$past",
      "$past_gclk", "$rose_gclk", "$fell_gclk", "$stable_gclk",
      "$changed_gclk", "$future_gclk", "$rising_gclk", "$falling_gclk",
      "$steady_gclk", "$changing_gclk",
   };

   for (int i = 0; i < ARRAY_LEN(names); i++) {
      if (icmp(name, names[i]))
         return true;
   }

   return false;
}

static bool is_global_clock(ident_t name)
{
   // Sampled value functions which use the global clocking event
   const char *str = istr(name);
   const size_t len = strlen(str);
   return len > 5 && strcmp(str + len - 5, "_gclk") == 0;
}

static void check_concat_sizes(vlog_node_t target, vlog_node_t value)
{
   // Called where the value must be a vector: the operands of a
   // concatenation can be the elements of an unpacked array, queue or
   // dynamic array

   if (unsized_numbers == NULL || vlog_kind(value) != V_CONCAT)
      return;
   else if (target != NULL) {
      if (vlog_kind(target) == V_CONCAT || vlog_kind(target) == V_STREAM
          || vlog_is_unresolved_name(target) || vlog_is_array(target)
          || vlog_is_dynamic(target) || vlog_is_string(target))
         return;
   }

   const int nparams = vlog_params(value);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(value, i);
      if (vlog_kind(p) == V_CONCAT)
         check_concat_sizes(NULL, p);
      else if (vlog_kind(p) == V_NUMBER && hset_contains(unsized_numbers, p))
         rule_at(vlog_loc(p), "a number in a concatenation should have a "
                 "size: this one is taken with %u bits",
                 number_width(vlog_number(p)));
   }
}

static vlog_node_t p_system_tf_call(vlog_kind_t kind)
{
   // system_tf_identifier [ ( list_of_arguments ) ]

   BEGIN("system task or function call");

   ident_t id = p_system_tf_identifier();

   if (is_sampled_value_function(id)) {
      vlog_node_t v = vlog_new(kind);
      vlog_set_ident(v, id);

      if (clocked != NULL && kind == V_SYS_FCALL && !is_global_clock(id))
         return p_sampled_value_function(v, id);

      if (peek() == tLPAREN)
         p_property_list_of_arguments();   // Can contain a clocking event

      if (is_global_clock(id))
         parse_error(CURRENT_LOC, "sorry, sampled value function %pQ is not "
                     "supported", id);
      else
         parse_error(CURRENT_LOC, "sorry, sampled value function %pQ can only "
                     "be used in a concurrent assertion or in a procedure "
                     "with a clock", id);

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   vlog_systf_t subk;
   switch (is_well_known(id)) {
   case W_DLR_SIGNED:   subk = V_SYSTF_SIGNED; break;
   case W_DLR_UNSIGNED: subk = V_SYSTF_UNSIGNED; break;
   case W_DLR_CLOG2:    subk = V_SYSTF_CLOG2; break;
   case W_DLR_SQRT:     subk = V_SYSTF_SQRT; break;
   case W_DLR_BITS:     subk = V_SYSTF_BITS; break;
   case W_DLR_RTOI:     subk = V_SYSTF_RTOI; break;
   case W_DLR_CEIL:     subk = V_SYSTF_CEIL; break;
   case W_DLR_FLOOR:    subk = V_SYSTF_FLOOR; break;
   case W_DLR_ISUNKNOWN: subk = V_SYSTF_ISUNKNOWN; break;
   case W_DLR_COUNTONES: subk = V_SYSTF_COUNTONES; break;
   case W_DLR_COUNTBITS: subk = V_SYSTF_COUNTBITS; break;
   case W_DLR_ONEHOT: subk = V_SYSTF_ONEHOT; break;
   case W_DLR_ONEHOT0: subk = V_SYSTF_ONEHOT0; break;
   case W_DLR_SIZE: subk = V_SYSTF_SIZE; break;
   case W_DLR_LEFT: subk = V_SYSTF_LEFT; break;
   case W_DLR_RIGHT: subk = V_SYSTF_RIGHT; break;
   case W_DLR_LOW: subk = V_SYSTF_LOW; break;
   case W_DLR_HIGH: subk = V_SYSTF_HIGH; break;
   case W_DLR_INCREMENT: subk = V_SYSTF_INCREMENT; break;
   case W_DLR_DIMENSIONS: subk = V_SYSTF_DIMENSIONS; break;
   case W_DLR_UNPACKED_DIMENSIONS: subk = V_SYSTF_UNPACKED_DIMENSIONS; break;
   default:
      if (icmp(id, "$typename"))
         subk = V_SYSTF_TYPENAME;
      else if (icmp(id, "$cast"))
         subk = V_SYSTF_CAST;
      else
         subk = V_SYSTF_NONE;
      break;
   }

   vlog_node_t v = vlog_new(kind);
   vlog_set_ident(v, id);
   vlog_set_subkind(v, subk);

   if (icmp(id, "$printtimescale"))
      vlog_set_ival(v, vlog_pack_time_scale(time_scale, time_precision));
   else if (kind == V_SYS_TCALL)
      vlog_set_ival(v, time_scale);
   else if (icmp(id, "$sformatf")) {
      // Needed to format times but a function call cannot store it
      const jit_scalar_t scale = { .integer = time_scale };
      const jit_scalar_t zero = { .integer = 0 };

      vlog_node_t k = vlog_new(V_NUMBER);
      vlog_set_number(k, number_from_jit(64, false, scale, zero));
      vlog_set_loc(k, CURRENT_LOC);

      vlog_add_param(v, k);
   }

   if (optional(tLPAREN)) {
      if (vlog_is_type_query(subk) && scan_type_argument()) {
         vlog_add_param(v, p_data_type());
         while (optional(tCOMMA))
            vlog_add_param(v, p_expression());
      }
      else if (icmp(id, "$dumpvars"))
         p_scope_arguments(v, 1);
      else if (icmp(id, "$sdf_annotate"))
         p_sdf_annotate_arguments(v);
      else if (icmp(id, "$printtimescale"))
         p_scope_arguments(v, 0);
      else
         p_list_of_arguments(v);
      consume(tRPAREN);
   }

   if (has_format_string(id) || subk == V_SYSTF_SIGNED
       || subk == V_SYSTF_UNSIGNED) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++)
         check_concat_sizes(NULL, vlog_param(v, i));
   }

   if (icmp(id, "$printtimescale") && vlog_params(v) == 0
       && vlog_symtab_in_package(symtab)) {
      // The instance is that of the caller
      LOCAL_TEXT_BUF tb = tb_new();
      vlog_node_t pack = vlog_symtab_own_package(symtab, NULL);
      if (pack != NULL)
         tb_istr(tb, vlog_ident2(pack));
      else
         tb_cat(tb, "$unit");
      tb_cat(tb, "::");

      vlog_node_t name = vlog_new(V_STRING);
      vlog_set_number(name, number_from_string(tb_get(tb), tb_len(tb)));
      vlog_set_loc(name, CURRENT_LOC);

      vlog_add_param(v, name);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool scan_hier_tf_name(void)
{
   // True if the next tokens may start a hierarchical task or function
   // name: the first component is an instance or not declared yet
   if (peek() != tID || peek_nth(2) != tDOT)
      return false;

   vlog_node_t d = peek_reference();
   if (d == NULL)
      return true;
   else if (!is_instance(d))
      return false;

   // May be a method of an object in an interface
   vlog_node_t iface = interface_of(d), member = NULL;
   if (iface != NULL && peek_nth(3) == tID && peek_nth(4) == tDOT)
      member = interface_member(iface, peek_ident(3));

   return member == NULL;
}

static token_t peek_after_hier_name(void)
{
   // Token after identifier { [ index ] . identifier }: only looks within
   // the token lookahead
   int n = 2;
   for (;;) {
      int next = n;
      if (peek_nth(n) == tLSQUARE) {
         int depth = 1;
         for (next++; next < TOKENQ_SIZE - 2 && depth > 0; next++) {
            const token_t tok = peek_nth(next);
            if (tok == tLSQUARE)
               depth++;
            else if (tok == tRSQUARE)
               depth--;
            else if (tok == tSEMI || tok == tEOF)
               return peek_nth(n);
         }
      }

      if (next + 2 >= TOKENQ_SIZE || peek_nth(next) != tDOT
          || peek_nth(next + 1) != tID)
         return peek_nth(n);

      n = next + 2;
   }
}

static bool scan_hier_index_call(bool is_stmt)
{
   // True for the name of a task or function in one element of an array of
   // instances or generate blocks as in "b[1].send(x)"
   if (peek() != tID || peek_nth(2) != tLSQUARE)
      return false;

   // The name is not known if it is that of a generate block
   vlog_node_t d = peek_reference();
   if (d != NULL && !is_instance(d))
      return false;

   const token_t next = peek_after_hier_name();
   return next == tLPAREN || (is_stmt && next == tSEMI);
}

static vlog_node_t p_tf_call(vlog_kind_t kind)
{
   // ps_or_hierarchical_tf_identifier { attribute_instance }
   //    [ ( list_of_arguments ) ]

   BEGIN("task or function call");

   if (peek() == tID && peek_scope() == 0 && is_let(peek_reference())) {
      ident_t id = peek_ident(1);
      vlog_node_t v = p_let_expression();
      parse_error(CURRENT_LOC, "let expression %pQ cannot be used as a "
                  "statement", id);
      return v;
   }

   const bool scoped = peek_scope() > 0;
   vlog_node_t d = peek() == tID ? peek_reference() : NULL;
   if (d != NULL && is_subroutine(d)
       && vlog_ident(d) != peek_ident(peek_scope() + 1)) {
      // Method of the current object or one which is static
      ident_t id = peek_ident(peek_scope() + 1);
      if (scoped)
         p_package_scoped_identifier();
      else {
         p_identifier();
         check_inherited(d, id);
      }

      vlog_node_t v =
         p_method_arguments(d, this_reference(scoped ? "super" : "this"), id);
      vlog_change_kind(v, kind);
      return v;
   }

   vlog_node_t v = vlog_new(kind);

   ident_t id;
   if (scoped && is_unit_prefix(peek_ident(1)) && peek_nth(3) == tID
       && peek_nth(4) == tLPAREN
       && vlog_symtab_query_unit(symtab, peek_ident(3)) == NULL) {
      // May be declared later
      consume(tID);
      consume(tSCOPE);

      id = p_identifier();
   }
   else if (scoped) {
      vlog_node_t decl = p_package_scoped_identifier();
      if (decl != NULL)
         vlog_set_ref(v, decl);

      id = decl != NULL ? vlog_ident(decl) : error_marker();
   }
   else
      id = p_identifier();

   if (peek() == tDOT || peek() == tLSQUARE) {
      // Hierarchical task or function name resolved during elaboration
      vlog_node_t href = p_hierarchical_identifier(id);
      vlog_set_ident(v, vlog_ident(href));
      vlog_set_value(v, href);
   }
   else
      vlog_set_ident(v, id);

   optional_attributes();

   if (optional(tLPAREN)) {
      p_list_of_arguments(v);
      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);

   if (!vlog_has_value(v) && !vlog_has_ref(v))
      vlog_symtab_lookup(symtab, v);

   return v;
}

static vlog_node_t p_method_call_root(void)
{
   // primary | implicit_class_handle

   BEGIN("method call root");

   return make_reference(p_identifier());
}

static void p_method_call_body(vlog_node_t v)
{
   // method_identifier { attribute_instance } [ ( list_of_arguments ) ]
   //   | built_in_method_call

   BEGIN("method call body");

   vlog_set_ident(v, p_identifier());

   if (optional(tLPAREN)) {
      p_list_of_arguments(v);
      consume(tRPAREN);
   }
}

static vlog_node_t p_method_call(void)
{
   // method_call_root . method_call_body

   if (peek() == tID && is_instance(peek_reference())) {
      // Object declared in an interface
      return p_member_select(p_hierarchical_identifier(p_identifier()));
   }

   return p_index_select(p_member_select(p_method_call_root()));
}

static vlog_node_t scale_time_function(vlog_node_t v)
{
   // The simulator counts femtoseconds but $time and $realtime return the
   // time in units of the current `timescale

   if (time_scale == 1 || vlog_kind(v) != V_SYS_FCALL)
      return v;

   const char *name = istr(vlog_ident(v));

   vlog_node_t k;
   if (strcmp(name, "$time") == 0) {
      const jit_scalar_t scale = { .integer = time_scale };
      const jit_scalar_t zero = { .integer = 0 };

      k = vlog_new(V_NUMBER);
      vlog_set_number(k, number_from_jit(64, false, scale, zero));

      // Round to the nearest time unit with ties rounding up
      const jit_scalar_t half = { .integer = time_scale / 2 };

      vlog_node_t h = vlog_new(V_NUMBER);
      vlog_set_number(h, number_from_jit(64, false, half, zero));
      vlog_set_loc(h, vlog_loc(v));

      vlog_node_t sum = vlog_new(V_BINARY);
      vlog_set_subkind(sum, V_BINARY_PLUS);
      vlog_set_left(sum, v);
      vlog_set_right(sum, h);
      vlog_set_loc(sum, vlog_loc(v));
      v = sum;
   }
   else if (strcmp(name, "$realtime") == 0) {
      k = vlog_new(V_REAL);
      vlog_set_dval(k, time_scale);
   }
   else if (strcmp(name, "$stime") == 0 && vlog_params(v) == 0) {
      // Only the low 32 bits of the scaled time are returned so the
      // implementation must divide
      const jit_scalar_t scale = { .integer = time_scale };
      const jit_scalar_t zero = { .integer = 0 };

      k = vlog_new(V_NUMBER);
      vlog_set_number(k, number_from_jit(64, false, scale, zero));
      vlog_set_loc(k, vlog_loc(v));

      vlog_add_param(v, k);
      return v;
   }
   else
      return v;

   vlog_set_loc(k, vlog_loc(v));

   vlog_node_t div = vlog_new(V_BINARY);
   vlog_set_subkind(div, V_BINARY_DIVIDE);
   vlog_set_left(div, v);
   vlog_set_right(div, k);
   vlog_set_loc(div, vlog_loc(v));
   return div;
}

static bool scan_randomize(void)
{
   // Call of the function in the built-in package

   if (peek_scope())
      return icmp(peek_ident(1), "std") && peek_nth(3) == tID
         && icmp(peek_ident(3), "randomize");
   else
      return peek() == tID && icmp(peek_ident(1), "randomize")
         && peek_nth(2) == tLPAREN && peek_reference() == NULL;
}

static void mark_class(hset_t **set, vlog_node_t class)
{
   if (*set == NULL)
      *set = hset_new(16);

   hset_insert(*set, ident_prefix(vlog_ident2(class), vlog_ident(class), '.'));
}

static bool is_marked_class(hset_t *set, vlog_node_t class)
{
   return set != NULL
      && hset_contains(set, ident_prefix(vlog_ident2(class),
                                         vlog_ident(class), '.'));
}

static bool is_random_class(vlog_node_t class)
{
   if (is_marked_class(random_bases, class))
      return true;

   for (; class != NULL; class = vlog_base_class(class)) {
      if (vlog_flags(class) & VLOG_F_RANDOM)
         return true;
   }

   return false;
}

static void set_random_class(vlog_node_t class)
{
   // The randomize method is virtual: a base class can be used to call the
   // one of a class with random members

   if (vlog_flags(class) & VLOG_F_RANDOM)
      return;

   vlog_set_flags(class, VLOG_F_RANDOM);

   bool called = is_marked_class(randomized, class);
   for (vlog_node_t c = vlog_base_class(class); c; c = vlog_base_class(c)) {
      called |= is_marked_class(randomized, c);
      mark_class(&random_bases, c);
   }

   if (called)
      parse_error(&state.last_loc, "sorry, method 'randomize' of an object is "
                  "not supported");
}

static vlog_node_t p_randomize_method(vlog_node_t class, vlog_kind_t kind)
{
   // Built-in method of a class, see 1800-2023 section 18.6.1.  This only
   // returns one if there are no random members and constraints.

   EXTEND("randomize method");

   const loc_t loc = state.last_loc;

   bool have_args = false;
   if (optional(tLPAREN)) {
      for (int depth = 1; depth > 0 && peek() != tEOF; ) {
         const token_t tok = peek();
         skip_token();
         depth += (tok == tLPAREN) - (tok == tRPAREN);
         have_args |= depth > 0;
      }
   }

   if (optional(tWITH)) {
      have_args = true;
      skip_braces();
   }

   if (have_args || is_random_class(class))
      parse_error(&loc, "sorry, method 'randomize' of an object is "
                  "not supported");

   mark_class(&randomized, class);

   vlog_node_t v = vlog_new(kind);
   vlog_set_ident(v, ident_new("$nvc_randomize"));
   vlog_set_subkind(v, V_SYSTF_NONE);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t randomize_statement(vlog_node_t call)
{
   vlog_node_t v = vlog_new(V_SYS_TCALL);
   vlog_set_ident(v, vlog_ident(call));
   vlog_set_subkind(v, vlog_subkind(call));
   vlog_set_loc(v, vlog_loc(call));
   return v;
}

static vlog_node_t p_randomize_call(vlog_kind_t kind)
{
   // [ std:: ] randomize ( [ variable_identifier_list ] )
   //    [ with constraint_block ]

   // Each variable is followed by the number of values of an enumeration
   // and these values

   BEGIN("randomize call");

   const bool scoped = peek_scope();
   if (scoped) {
      consume(tID);
      consume(tSCOPE);
   }

   consume(tID);

   const vlog_kind_t sys_kind =
      kind == V_USER_TCALL ? V_SYS_TCALL : V_SYS_FCALL;

   vlog_node_t class = scoped ? NULL : vlog_symtab_class(symtab, 0);
   if (class != NULL)   // See 1800-2023 section 18.12
      return p_randomize_method(class, sys_kind);

   vlog_node_t v = vlog_new(sys_kind);
   vlog_set_ident(v, ident_new("$nvc_randomize"));
   vlog_set_subkind(v, V_SYSTF_NONE);

   if (optional(tLPAREN)) {
      while (not_at_token(tRPAREN)) {
         vlog_node_t arg = p_expression();
         vlog_node_t type = NULL;
         if (vlog_kind(arg) == V_REF && vlog_has_ref(arg)) {
            switch (vlog_kind(vlog_ref(arg))) {
            case V_VAR_DECL:
            case V_LOCAL_DECL:
            case V_TF_PORT_DECL:
               type = vlog_get_type(arg);
               break;
            default:
               break;
            }
         }

         if (type == NULL)
            parse_error(vlog_loc(arg), "argument of randomize must be the name "
                        "of a variable");
         else if (vlog_flags(vlog_ref(arg)) & VLOG_F_CONST)
            parse_error(vlog_loc(arg), "cannot randomize a constant");
         else if (vlog_is_real(arg) || vlog_is_string(arg)
                  || vlog_kind(type) == V_CLASS_DECL)
            parse_error(vlog_loc(arg), "argument of randomize must have an "
                        "integral type");
         else if (vlog_ranges(vlog_ref(arg)) > 0
                  || vlog_kind(type) == V_TYPE_DECL
                  || ((vlog_kind(type) == V_STRUCT_DECL
                       || vlog_kind(type) == V_UNION_DECL)
                      && !(vlog_flags(type) & VLOG_F_PACKED)))
            parse_error(vlog_loc(arg), "sorry, variables of this type cannot "
                        "be randomized");
         else {
            const bool is_enum = vlog_kind(type) == V_ENUM_DECL;
            const int nvalues = is_enum ? vlog_decls(type) : 0;

            vlog_node_t k = vlog_new(V_NUMBER);
            vlog_set_number(k, number_from_int(nvalues));
            vlog_set_loc(k, vlog_loc(arg));

            vlog_add_param(v, arg);
            vlog_add_param(v, k);

            for (int i = 0; i < nvalues; i++) {
               vlog_node_t d = vlog_decl(type, i);
               vlog_node_t r = vlog_new(V_REF);
               vlog_set_ident(r, vlog_ident(d));
               vlog_set_ref(r, d);
               vlog_set_loc(r, vlog_loc(arg));

               vlog_add_param(v, r);
            }
         }

         if (!optional(tCOMMA))
            break;
      }

      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);

   if (optional(tWITH)) {
      parse_error(&state.last_loc, "sorry, randomize with constraints is not "
                  "supported");

      int depth = 0;
      do {
         switch (peek()) {
         case tLBRACE: depth++; break;
         case tRBRACE: depth--; break;
         }
         skip_token();
      } while (depth > 0 && not_at_token(tENDMODULE));
   }

   return v;
}

static vlog_node_t p_subroutine_call(vlog_kind_t kind)
{
   // tf_call | system_tf_call | method_call | [ std:: ] randomize_call

   BEGIN("subroutine call");

   if (peek() == tSYSTASK)
      return p_system_tf_call(kind);
   else if (scan_randomize())
      return p_randomize_call(kind);
   else if (peek_nth(2) == tDOT && !scan_hier_tf_name())
      return p_method_call();
   else
      return p_tf_call(kind);
}

static vlog_node_t p_mintypmax_expression(vlog_node_t dt)
{
   // expression | expression : expression : expression

   BEGIN("mintypmax expression");

   vlog_node_t e = p_pattern_or_expression(dt);

   if (optional(tCOLON)) {
      vlog_node_t mtm = vlog_new(V_MIN_TYP_MAX);
      vlog_set_left(mtm, e);
      vlog_set_value(mtm, p_expression());

      consume(tCOLON);
      vlog_set_right(mtm, p_expression());

      return mtm;
   }

   return e;
}

static vlog_node_t p_concatenation_operand(void)
{
   // expression

   // The size of every operand must be known, see 1800-2023 section 11.4.12
   bool unsized = false;
   if (scan(tUNSNUM, tNUMBER)) {
      const token_t next = peek_nth(2);
      if (next == tCOMMA || next == tRBRACE) {
         const char *str = state.tokenq[state.tokenq_tail].lval.str;
         unsized = peek() == tUNSNUM || str[0] == '\'';
      }
   }

   vlog_node_t v = p_expression();

   if (unsized) {
      if (unsized_numbers == NULL)
         unsized_numbers = hset_new(16);

      hset_insert(unsized_numbers, v);   // See check_concat_sizes
   }

   return v;
}

static vlog_node_t p_concatenation(vlog_node_t head)
{
   // { expression { , expression } }

   BEGIN_WITH_HEAD("concatenation", head);

   if (head == NULL) {
      consume(tLBRACE);
      head = p_concatenation_operand();
   }

   vlog_node_t v = vlog_new(V_CONCAT);
   vlog_add_param(v, head);

   while (optional(tCOMMA))
      vlog_add_param(v, p_concatenation_operand());

   consume(tRBRACE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_multiple_concatenation(vlog_node_t head)
{
   // { expression concatenation }

   BEGIN_WITH_HEAD("multiple concatenation", head);

   vlog_node_t v = p_concatenation(NULL);
   vlog_set_value(v, head);

   consume(tRBRACE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_concatenation_select(vlog_node_t head)
{
   // concatenation [ [ range_expression ] ]

   // Written as a shift and a cast as the operand has no declaration.  The
   // unknown bit gives the value of the bits outside of the concatenation.

   EXTEND("concatenation select");

   consume(tLSQUARE);

   vlog_node_t low = p_expression(), width = NULL;
   if (scan(tCOLON, tINDEXPOS, tINDEXNEG)) {
      const token_t tok = one_of(tCOLON, tINDEXPOS, tINDEXNEG);
      vlog_node_t right = p_constant_expression();
      vlog_node_t one = make_number(1, CURRENT_LOC);

      switch (tok) {
      case tINDEXPOS:
         width = right;
         break;
      case tINDEXNEG:
         width = right;
         low = make_binary(V_BINARY_PLUS,
                           make_binary(V_BINARY_MINUS, low, right, CURRENT_LOC),
                           one, CURRENT_LOC);
         break;
      default:
         width = make_binary(V_BINARY_PLUS,
                             make_binary(V_BINARY_MINUS, low, right,
                                         CURRENT_LOC),
                             one, CURRENT_LOC);
         low = right;
         break;
      }
   }
   else
      width = make_number(1, CURRENT_LOC);

   consume(tRSQUARE);

   vlog_node_t x = vlog_new(V_NUMBER);
   vlog_set_loc(x, CURRENT_LOC);
   vlog_set_number(x, number_new("1'bx", CURRENT_LOC));

   vlog_node_t concat = vlog_new(V_CONCAT);
   vlog_set_loc(concat, CURRENT_LOC);
   vlog_add_param(concat, x);
   vlog_add_param(concat, head);

   vlog_node_t sign = vlog_new(V_SYS_FCALL);
   vlog_set_ident(sign, well_known(W_DLR_SIGNED));
   vlog_set_subkind(sign, V_SYSTF_SIGNED);
   vlog_set_loc(sign, CURRENT_LOC);
   vlog_add_param(sign, concat);

   vlog_node_t cast = vlog_new(V_CAST);
   vlog_set_subkind(cast, V_CAST_WIDTH);
   vlog_set_left(cast, width);
   vlog_set_loc(cast, CURRENT_LOC);
   vlog_set_value(cast, make_binary(V_BINARY_SHIFT_RA, sign, low,
                                    CURRENT_LOC));

   vlog_node_t v = vlog_new(V_SYS_FCALL);
   vlog_set_ident(v, well_known(W_DLR_UNSIGNED));
   vlog_set_subkind(v, V_SYSTF_UNSIGNED);
   vlog_set_loc(v, CURRENT_LOC);
   vlog_add_param(v, cast);
   return v;
}

static vlog_node_t p_streaming_concatenation(bool is_lvalue)
{
   // { stream_operator [ slice_size ] stream_concatenation }

   EXTEND("streaming concatenation");   // Consumed {

   vlog_node_t v = vlog_new(V_STREAM);
   vlog_set_subkind(v, one_of(tSHIFTLL, tSHIFTRL) == tSHIFTLL
                    ? V_STREAM_LEFT : V_STREAM_RIGHT);

   if (scan_type_argument()) {
      vlog_node_t bits = vlog_new(V_SYS_FCALL);
      vlog_set_ident(bits, well_known(W_DLR_BITS));
      vlog_set_subkind(bits, V_SYSTF_BITS);
      vlog_add_param(bits, p_data_type());
      vlog_set_loc(bits, &state.last_loc);

      vlog_set_value(v, bits);
   }
   else if (peek() != tLBRACE)
      vlog_set_value(v, p_expression());

   consume(tLBRACE);

   do {
      vlog_add_param(v, is_lvalue ? p_variable_lvalue() : p_expression());

      if (peek() == tWITH) {
         parse_error(&state.last_loc, "sorry, streaming concatenations with "
                     "an array range are not supported");
         drop_tokens_until(&state, tRBRACE);
         break;
      }
   } while (optional(tCOMMA));

   consume(tRBRACE);
   consume(tRBRACE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_package_identifier(void)
{
   // identifier

   BEGIN("package identifier");

   ident_t id = p_identifier();

   vlog_node_t v = find_package(id);
   if (v == NULL)
      parse_error(&state.last_loc, "no package named %pQ in working "
                  "library", id);

   return v;
}

static vlog_node_t p_package_scope(void)
{
   // package_identifier :: | $unit ::

   BEGIN("package scope");

   switch (peek()) {
   case tID:
      {
         vlog_node_t v = p_package_identifier();
         consume(tSCOPE);
         return v;
      }
   default:
      one_of(tID);
      return NULL;
   }
}

static vlog_node_t p_assignment_pattern_expression(vlog_node_t dt);
static vlog_node_t p_dynamic_array_new(vlog_node_t dt);
static bool is_template(vlog_node_t v);

static vlog_node_t p_class_scope(vlog_node_t v)
{
   // { :: identifier } where V is the class for the first name

   while (peek() == tSCOPE && peek_nth(2) == tID) {
      vlog_node_t class = scope_class(v);
      if (class == NULL) {
         parse_error(&state.last_loc, "%pQ is not a class", vlog_ident(v));
         drop_tokens_until(&state, tID);
         return NULL;
      }

      // See 1800-2023 section 8.25.1
      if (is_template(v))
         rule_at(&state.last_loc, "class %pQ has parameters and should be "
                 "followed by #() before ::", vlog_ident(v));

      consume(tSCOPE);

      ident_t id = p_identifier();
      vlog_node_t owner = NULL, d = vlog_class_member(class, id, &owner);
      if (d == NULL) {
         if (vlog_flags(class) & VLOG_F_FORWARD)
            parse_error(&state.last_loc, "class %pQ must be declared before "
                        "its members can be used", vlog_ident(class));
         else
            parse_error(&state.last_loc, "class %pQ has no field named %pQ",
                        vlog_ident(class), id);
         return NULL;
      }

      check_visible(d, owner, id);
      v = d;
   }

   return v;
}

static vlog_node_t p_package_scoped_identifier(void)
{
   // package_scope identifier | class_scope identifier

   if (peek_scope() && is_unit_prefix(peek_ident(1))) {
      consume(tID);
      consume(tSCOPE);

      ident_t id = p_identifier();
      vlog_node_t v = vlog_symtab_query_unit(symtab, id);
      if (v == NULL)
         parse_error(&state.last_loc, "no declaration of %pQ in the "
                     "compilation unit scope", id);
      else
         v = p_class_scope(v);

      return v;
   }

   if (peek_scope()) {
      vlog_node_t d = vlog_symtab_query(symtab, peek_ident(1));
      if (scope_class(d) != NULL) {
         consume(tID);
         return p_class_scope(d);
      }
   }

   vlog_node_t pack = p_package_scope();
   ident_t id = p_identifier();

   if (pack == NULL)
      return NULL;

   vlog_node_t v = vlog_symtab_query_package(symtab, pack, id);
   if (v == NULL)
      parse_error(&state.last_loc, "package %pQ does not contain a "
                  "declaration of %pQ", vlog_ident2(pack), id);
   else
      v = p_class_scope(v);

   return v;
}

static vlog_node_t p_type_identifier(void)
{
   // [ package_scope ] type_identifier

   if (peek_scope() == 0) {
      ident_t id = p_identifier();
      vlog_symtab_used(symtab, id, &state.last_loc);
      return unadorned_class(get_data_type(id), id);
   }

   vlog_node_t v = p_package_scoped_identifier();
   if (v == NULL)
      return logic_type();
   else if (!is_data_type(v)) {
      diag_t *d = diag_new(DIAG_ERROR, &state.last_loc);
      diag_printf(d, "%pQ is not a data type", vlog_ident(v));
      diag_hint(d, vlog_loc(v), "%pQ declared here", vlog_ident(v));
      diag_emit(d);

      return logic_type();
   }

   return default_class(v);
}

static vlog_node_t array_concatenation(vlog_node_t v, vlog_node_t dt)
{
   // A concatenation assigned to an unpacked array has elements or other
   // arrays as operands, see 1800-2023 section 10.10

   if (dt == NULL || vlog_kind(v) != V_CONCAT || vlog_has_value(v))
      return v;

   vlog_node_t type = vlog_value_type(dt);
   if (type == NULL)
      return v;
   else if (vlog_kind(type) == V_TYPE_DECL) {
      if (!vlog_has_dynamic_dims(type))
         return v;
   }
   else if (vlog_kind(type) != V_DATA_TYPE || !vlog_is_array(type))
      return v;

   vlog_node_t p = vlog_new(V_PATTERN_EXPR);
   vlog_set_type(p, type);
   vlog_set_loc(p, vlog_loc(v));

   vlog_node_t elem = vlog_element_type(type, 0);

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t right = array_concatenation(vlog_param(v, i), elem);
      if (vlog_kind(right) == V_CONCAT && vlog_params(right) == 0)
         continue;   // Empty queue does not add an element

      vlog_node_t item = vlog_new(V_PATTERN_ITEM);
      vlog_set_loc(item, vlog_loc(right));
      vlog_set_right(item, right);

      vlog_node_t pos = vlog_new(V_EMPTY);
      vlog_set_loc(pos, vlog_loc(right));
      vlog_set_left(item, pos);

      vlog_add_param(p, item);
   }

   return p;
}

static vlog_node_t p_pattern_or_expression(vlog_node_t dt)
{
   // The type of an assignment pattern is given by its context which is
   // the same for the operands of the conditional operator

   if (peek() == tTICK && dt != NULL && vlog_is_unresolved_name(dt)) {
      // The type is that of an object in another instance
      const bool save = untyped_pattern;
      untyped_pattern = true;
      vlog_node_t v = p_assignment_pattern_expression(NULL);
      untyped_pattern = save;
      return v;
   }
   else if (peek() == tTICK)
      return p_assignment_pattern_expression(dt ? vlog_pattern_type(dt) : NULL);
   else if (peek() == tNEW && peek_nth(2) == tLSQUARE && dt != NULL)
      return p_dynamic_array_new(vlog_value_type(dt));
   else if (peek() == tNEW && dt != NULL)
      return p_class_new(vlog_get_type(dt));

   BEGIN("expression");

   const bool save_untyped = untyped_pattern;
   untyped_pattern = false;

   vlog_node_t head;
   if (dt != NULL && peek() == tLPAREN)
      head = p_parenthesised_expression(dt);
   else
      head = p_nonbinary_expression();

   vlog_node_t v = p_binary_expression(head, 0, dt);
   untyped_pattern = save_untyped;
   return array_concatenation(v, dt);
}

static vlog_node_t get_type_parameter(vlog_node_t dt)
{
   // The type parameter which a dependent type is made from: this marks a
   // nested pattern as incomplete until the type is known

   while (vlog_kind(dt) != V_TYPE_DECL || !(vlog_flags(dt) & VLOG_F_TYPE_PARAM))
      dt = vlog_type(dt);

   return dt;
}

static void p_pattern_replication(vlog_node_t expr, vlog_node_t count,
                                  vlog_node_t type)
{
   // constant_expression { expression { , expression } }

   EXTEND("assignment pattern");

   if (vlog_params(expr) > 0)
      parse_error(vlog_loc(count), "replication must be the only item of an "
                  "assignment pattern");

   vlog_set_value(expr, count);

   consume(tLBRACE);

   do {
      vlog_node_t v = vlog_new(V_PATTERN_ITEM);

      vlog_node_t right = p_pattern_or_expression(type);
      vlog_set_right(v, right);
      vlog_set_loc(v, vlog_loc(right));

      vlog_node_t pos = vlog_new(V_EMPTY);
      vlog_set_loc(pos, vlog_loc(right));
      vlog_set_left(v, pos);

      vlog_add_param(expr, v);
   } while (optional(tCOMMA));

   consume(tRBRACE);
}

static bool is_member_key(vlog_node_t dt)
{
   // True if the next tokens are a name used as the key of an assignment
   // pattern which is not certainly a data type or constant index

   if (peek() != tID || peek_nth(2) != tCOLON)
      return false;
   else if (dt == NULL || is_dependent_type(dt))
      return true;   // Depends on the actual type

   switch (vlog_kind(dt)) {
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const int ndecls = vlog_decls(dt);
         for (int i = 0; i < ndecls; i++) {
            if (vlog_ident(vlog_decl(dt, i)) == peek_ident(1))
               return true;
         }

         vlog_node_t d = peek_reference();
         return d == NULL || !is_data_type(d);
      }
   default:
      return peek_reference() == NULL;
   }
}

static void p_assignment_pattern(vlog_node_t expr)
{
   // '{ expression { , expression } }
   //    | '{ structure_pattern_key : expression
   //          { , structure_pattern_key : expression } }
   //    | '{ array_pattern_key : expression
   //          { , array_pattern_key : expression } }
   //    | '{ constant_expression { expression { , expression } } }

   BEGIN("assignment pattern");

   consume(tTICK);
   consume(tLBRACE);

   vlog_node_t dt = NULL;
   if (vlog_has_type(expr))
      dt = vlog_type(expr);   // Not known for a type parameter
   else if (!untyped_pattern)
      parse_error(CURRENT_LOC, "cannot determine type of assignment pattern");

   if (peek() == tRBRACE && dt != NULL && vlog_is_dynamic(expr)) {
      consume(tRBRACE);   // Same as an empty concatenation
      return;
   }

   const bool is_assoc = dt != NULL && vlog_assoc_dim(dt) != NULL;
   vlog_node_t elem = is_assoc ? vlog_element_type(dt, 0) : NULL;

   bool have_error = false;
   do {
      vlog_node_t v = vlog_new(V_PATTERN_ITEM);

      if (optional(tDEFAULT)) {
         vlog_set_loc(v, &state.last_loc);
         consume(tCOLON);

         // A nested pattern is the value of each element of an array
         vlog_node_t type = NULL;
         if (dt != NULL && vlog_has_dynamic_dims(dt))
            type = vlog_element_type(dt, 0);
         else if (dt != NULL && vlog_kind(dt) == V_DATA_TYPE)
            type = is_dependent_type(dt)
               ? get_type_parameter(dt) : vlog_element_type(dt, 0);

         vlog_set_right(v, p_pattern_or_expression(type));
      }
      else if (is_assoc) {
         vlog_node_t head = p_expression();
         vlog_set_loc(v, vlog_loc(head));

         if (optional(tCOLON)) {
            vlog_set_left(v, head);
            vlog_set_right(v, p_pattern_or_expression(elem));
         }
         else {
            parse_error(vlog_loc(head), "each element in the assignment "
                        "pattern of an associative array must have an index");
            vlog_set_left(v, head);
            vlog_set_right(v, head);
         }
      }
      else if (is_member_key(dt)) {
         vlog_node_t type = peek_reference();
         if (type != NULL && !is_data_type(type))
            type = NULL;

         ident_t id = p_identifier();
         vlog_node_t member = NULL;

         vlog_node_t ref = vlog_new(V_REF);
         vlog_set_ident(ref, id);
         vlog_set_loc(ref, &state.last_loc);

         if (dt != NULL && is_dependent_type(dt))
            member = get_type_parameter(dt);
         else if (dt != NULL) {
            switch (vlog_kind(dt)) {
            case V_UNION_DECL:
            case V_STRUCT_DECL:
               {
                  bool found = false;
                  const int ndecls = vlog_decls(dt);
                  for (int i = 0; i < ndecls; i++) {
                     vlog_node_t d = vlog_decl(dt, i);
                     if (vlog_ident(d) == id) {
                        vlog_set_ref(ref, d);
                        member = d;
                        found = true;
                        break;
                     }
                  }

                  if (!found && !have_error) {
                     diag_t *d = diag_new(DIAG_ERROR, &state.last_loc);
                     diag_printf(d, "struct or union has no field %pQ", id);
                     diag_hint(d, vlog_loc(dt), "data type declared here");
                     diag_emit(d);
                     have_error = true;
                  }
               }
               break;
            default:
               if (!have_error) {
                  parse_error(&state.last_loc, "cannot use structure pattern "
                              "key with this data type");
                  have_error = true;
               }
               break;
            }
         }

         if (type != NULL && !vlog_has_ref(ref)) {
            // Can be a member with the same name when the type is known
            vlog_set_ref(ref, type);
            member = type;
         }

         vlog_set_left(v, ref);
         vlog_set_loc(v, &state.last_loc);

         consume(tCOLON);

         vlog_set_right(v, p_pattern_or_expression(member));
      }
      else if (scan_type_argument()) {
         vlog_node_t type = p_data_type();
         vlog_set_left(v, type);
         vlog_set_loc(v, CURRENT_LOC);

         consume(tCOLON);

         if (is_dependent_type(type))
            type = get_type_parameter(type);

         vlog_set_right(v, p_pattern_or_expression(type));
      }
      else {
         vlog_node_t type = vlog_element_type(dt, vlog_params(expr));
         if (dt != NULL && is_dependent_type(dt)
             && !vlog_has_dynamic_dims(dt))
            type = get_type_parameter(dt);

         vlog_node_t head = p_pattern_or_expression(type);
         vlog_set_loc(v, vlog_loc(head));

         if (optional(tCOLON)) {
            vlog_set_left(v, head);
            vlog_set_right(v, p_pattern_or_expression(type));
         }
         else if (peek() == tLBRACE) {
            p_pattern_replication(expr, head, type);
            break;
         }
         else {
            // Associated by position
            vlog_node_t pos = vlog_new(V_EMPTY);
            vlog_set_loc(pos, vlog_loc(head));

            vlog_set_left(v, pos);
            vlog_set_right(v, head);
         }
      }

      vlog_add_param(expr, v);
   } while (optional(tCOMMA));

   consume(tRBRACE);
}

static vlog_node_t p_assignment_pattern_expression(vlog_node_t dt)
{
   // [ assignment_pattern_expression_type ] assignment_pattern

   BEGIN("assignment pattern expression");

   if (dt == NULL && peek() == tID) {
      dt = p_type_identifier();
      dt = vlog_value_type(dt);
   }

   vlog_node_t v = vlog_new(V_PATTERN_EXPR);
   vlog_set_type(v, dt);

   p_assignment_pattern(v);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_casting_type(vlog_node_t cast, vlog_node_t head)
{
   // simple_type | constant_primary | signing | string | const

   BEGIN("casting type");

   if (head != NULL) {
      vlog_set_subkind(cast, V_CAST_WIDTH);
      vlog_set_left(cast, head);
      return;
   }

   vlog_set_subkind(cast, V_CAST_TYPE);

   switch (peek()) {
   case tID:
      vlog_set_type(cast, p_type_identifier());
      check_no_unpacked_dims(vlog_type(cast), "the type of a cast");
      break;
   case tBIT:
   case tLOGIC:
   case tREG:
      vlog_set_type(cast, p_integer_vector_type());
      break;
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
      vlog_set_type(cast, p_non_integer_type());
      break;
   case tSTRINGK:
      vlog_set_type(cast, p_data_type());
      break;
   case tTYPE:
      vlog_set_type(cast, p_data_type());
      check_no_unpacked_dims(vlog_type(cast), "the type of a cast");
      break;
   default:
      {
         vlog_node_t dt = p_integer_atom_type();
         if (vlog_subkind(dt) != DT_TIME)
            vlog_set_flags(dt, VLOG_F_SIGNED);
         vlog_set_type(cast, dt);
      }
      break;
   }
}

static vlog_node_t p_cast(vlog_node_t head)
{
   // casting_type ' ( expression )

   BEGIN_WITH_HEAD("cast", head);

   vlog_node_t v;
   if (head == NULL && scan(tSIGNED, tUNSIGNED)) {
      // Same as the $signed and $unsigned system functions, see 1800-2023
      // section 11.7
      const bool is_signed = !!(p_signing() & VLOG_F_SIGNED);
      v = vlog_new(V_SYS_FCALL);
      vlog_set_subkind(v, is_signed ? V_SYSTF_SIGNED : V_SYSTF_UNSIGNED);
      vlog_set_ident(v, well_known(is_signed ? W_DLR_SIGNED : W_DLR_UNSIGNED));
   }
   else if (head == NULL && peek() == tCONST) {
      consume(tCONST);
      parse_error(&state.last_loc, "sorry, const casts are not supported");
      v = vlog_new(V_CAST);
      vlog_set_subkind(v, V_CAST_TYPE);
      vlog_set_type(v, logic_type());
   }
   else {
      v = vlog_new(V_CAST);
      p_casting_type(v, head);
   }

   consume(tTICK);
   consume(tLPAREN);

   if (vlog_kind(v) == V_CAST)
      vlog_set_value(v, p_expression());
   else
      vlog_add_param(v, p_expression());

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool scan_assignment_operator(void)
{
   return scan(tEQ, tPLUSEQ, tMINUSEQ, tTIMESEQ, tDIVEQ, tPERCENTEQ, tAMPEQ,
               tBAREQ, tCARETEQ, tLSLEQ, tLSREQ, tASLEQ, tASREQ);
}

static bool is_lvalue(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_STREAM:
      return true;
   case V_CONCAT:
      return !vlog_has_value(v);
   default:
      return false;
   }
}

static vlog_node_t p_parenthesised_expression(vlog_node_t dt)
{
   // ( mintypmax_expression ) | ( mintypmax_expression ) ' ( expression )
   //   | ( operator_assignment )

   consume(tLPAREN);

   vlog_node_t v = p_mintypmax_expression(dt);

   if (scan_assignment_operator() && is_lvalue(v))
      v = p_operator_assignment(v);

   consume(tRPAREN);

   if (peek() == tTICK && peek_nth(2) == tLPAREN)
      return p_cast(v);
   else
      return v;
}

static vlog_node_t p_last_index(void)
{
   // $

   BEGIN("last index");

   consume(tDOLLAR);

   vlog_node_t zero = vlog_new(V_NUMBER);
   vlog_set_number(zero, number_from_int(0));
   vlog_set_loc(zero, CURRENT_LOC);

   vlog_node_t prefix = index_prefix;
   if (prefix == NULL || !vlog_is_dynamic(prefix)
       || vlog_assoc_dim(prefix) != NULL) {
      parse_error(CURRENT_LOC, "$ can only be used in the index of a queue");
      return zero;
   }

   if (vlog_kind(prefix) == V_BIT_SELECT) {
      // The next index is added to this node
      const int nparams = vlog_params(prefix);
      vlog_node_t copy = vlog_new(V_BIT_SELECT);
      vlog_set_value(copy, vlog_value(prefix));
      vlog_set_loc(copy, vlog_loc(prefix));

      for (int i = 0; i < nparams; i++)
         vlog_add_param(copy, vlog_param(prefix, i));

      prefix = copy;
   }

   vlog_node_t size = vlog_new(V_SYS_FCALL);
   vlog_set_ident(size, ident_new("$size"));
   vlog_set_subkind(size, V_SYSTF_SIZE);
   vlog_add_param(size, prefix);
   vlog_set_loc(size, CURRENT_LOC);

   vlog_node_t one = vlog_new(V_NUMBER);
   vlog_set_number(one, number_from_int(1));
   vlog_set_loc(one, CURRENT_LOC);

   vlog_node_t v = vlog_new(V_BINARY);
   vlog_set_subkind(v, V_BINARY_MINUS);
   vlog_set_left(v, size);
   vlog_set_right(v, one);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

typedef struct {
   vlog_node_t  decl;
   vlog_node_t *actuals;
   hset_t      *body;
} let_expand_t;

static bool is_let(vlog_node_t d)
{
   // Stored like a function without a scope which only the parser uses

   return d != NULL && vlog_kind(d) == V_FUNC_DECL && !vlog_has_ident2(d);
}

static void let_body_cb(vlog_node_t v, void *context)
{
   let_expand_t *le = context;
   hset_insert(le->body, v);
}

static bool let_copy_pred(vlog_node_t v, void *context)
{
   let_expand_t *le = context;
   return hset_contains(le->body, v);
}

static vlog_node_t let_rewrite_cb(vlog_node_t v, void *context)
{
   let_expand_t *le = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         const int nports = vlog_ports(le->decl);
         for (int i = 0; i < nports; i++) {
            if (vlog_port(le->decl, i) == d)
               return le->actuals[i];
         }
      }
      return v;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      switch (vlog_kind(vlog_value(v))) {
      case V_REF:
      case V_HIER_REF:
      case V_MEMBER_REF:
         return v;
      case V_BIT_SELECT:
         if (vlog_kind(v) == V_PART_SELECT)
            return v;
         // Fall-through
      default:
         parse_error(CURRENT_LOC, "sorry, this argument of let expression %pQ "
                     "must be the name of an object", vlog_ident(le->decl));
         return v;
      }
   default:
      return v;
   }
}

static vlog_node_t p_let_expression(void)
{
   // let_identifier [ ( [ let_list_of_arguments ] ) ]

   BEGIN("let expression");

   vlog_node_t decl = peek_reference();
   ident_t id = p_identifier();

   const int nports = vlog_ports(decl);
   vlog_node_t *actuals LOCAL = xcalloc_array(nports + 1, sizeof(vlog_node_t));

   if (optional(tLPAREN)) {
      int pos = 0;
      if (peek() != tRPAREN) {
         do {
            int nth = pos++;
            if (optional(tDOT)) {
               ident_t name = p_identifier();
               for (nth = 0; nth < nports; nth++) {
                  if (vlog_ident(vlog_port(decl, nth)) == name)
                     break;
               }

               if (nth == nports)
                  parse_error(&state.last_loc, "let expression %pQ does not "
                              "have an argument named %pQ", id, name);

               consume(tLPAREN);
               if (peek() != tRPAREN) {
                  vlog_node_t value = p_expression();
                  if (nth < nports)
                     actuals[nth] = value;
               }
               consume(tRPAREN);
            }
            else if (peek() != tCOMMA && peek() != tRPAREN) {
               vlog_node_t value = p_expression();
               if (nth < nports)
                  actuals[nth] = value;
               else if (nth == nports)
                  parse_error(vlog_loc(value), "let expression %pQ has only %d "
                              "arguments", id, nports);
            }
         } while (optional(tCOMMA));
      }

      consume(tRPAREN);
   }

   for (int i = 0; i < nports; i++) {
      if (actuals[i] != NULL)
         continue;

      vlog_node_t p = vlog_port(decl, i);
      if (vlog_has_value(p))
         actuals[i] = vlog_value(p);
      else {
         parse_error(CURRENT_LOC, "missing argument %pQ of let expression %pQ",
                     vlog_ident(p), id);
         return dummy_expression();
      }
   }

   vlog_node_t body = vlog_value(vlog_stmt(decl, 0));

   let_expand_t le = {
      .decl    = decl,
      .actuals = actuals,
      .body    = hset_new(64),
   };
   vlog_visit(body, let_body_cb, &le);

   vlog_node_t copy = vlog_copy(body, let_copy_pred, &le);
   hset_free(le.body);

   return vlog_rewrite(copy, NULL, let_rewrite_cb, &le);
}

static vlog_node_t p_typed_new(void)
{
   // class_scope new [ ( list_of_arguments ) ]

   vlog_node_t d;
   if (peek_scope() > 2)
      d = p_package_scoped_identifier();
   else
      d = vlog_symtab_query(symtab, p_identifier());

   consume(tSCOPE);

   return p_class_new(scope_class(d));
}

static bool scan_process_scope(void)
{
   // The static members of the built-in process class

   if (peek() == tID && icmp(peek_ident(1), "std") && peek_nth(2) == tSCOPE
       && peek_nth(3) == tID && icmp(peek_ident(3), "process")
       && peek_nth(4) == tSCOPE && peek_nth(5) == tID)
      return find_package(peek_ident(1)) == NULL;

   return peek() == tID && peek_nth(2) == tSCOPE && peek_nth(3) == tID
      && icmp(peek_ident(1), "process")
      && vlog_symtab_query(symtab, peek_ident(1)) == NULL
      && find_package(peek_ident(1)) == NULL;
}

static vlog_node_t p_process_member(void)
{
   // [ std :: ] process :: self [ ( ) ] | [ std :: ] process :: state_name

   BEGIN("member of process class");

   static const char *const states[] = {
      "FINISHED", "RUNNING", "WAITING", "SUSPENDED", "KILLED"
   };

   if (icmp(peek_ident(1), "std") && peek_nth(4) == tSCOPE) {
      consume(tID);
      consume(tSCOPE);
   }

   consume(tID);
   consume(tSCOPE);

   ident_t id = peek_ident(1);
   for (int i = 0; i < ARRAY_LEN(states); i++) {
      if (id == ident_new(states[i])) {
         consume(tID);

         vlog_node_t v = vlog_new(V_NUMBER);
         vlog_set_number(v, number_from_int(i));
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   }

   vlog_node_t dt = vlog_new(V_DATA_TYPE);
   vlog_set_subkind(dt, DT_PROCESS);
   vlog_set_loc(dt, CURRENT_LOC);

   vlog_node_t null = vlog_new(V_NULL);
   vlog_set_type(null, dt);
   vlog_set_loc(null, CURRENT_LOC);

   vlog_node_t v = vlog_new(V_METHOD_CALL);
   vlog_set_value(v, null);
   p_method_call_body(v);
   vlog_set_loc(v, CURRENT_LOC);

   vlog_symtab_lookup(symtab, v);
   return v;
}

static bool scan_class_function(void)
{
   // True for the name of a class method which can be called without the
   // parentheses, see 1800-2023 section 13.5.5.  Inside the function this is
   // the variable with the result.

   vlog_node_t d = peek_reference();
   return d != NULL && vlog_kind(d) == V_FUNC_DECL && vlog_has_type(d)
      && vlog_ident(d) != peek_ident(peek_scope() + 1)
      && !vlog_symtab_inside(symtab, d);
}

static vlog_node_t p_primary(void)
{
   // primary_literal | empty_queue
   // | [ class_qualifier | package_scope ] hierarchical_identifier select
   // | concatenation [ [ range_expression ] ]
   // | multiple_concatenation [ [ range_expression ] ]
   // | function_subroutine_call
   // | let_expression | ( mintypmax_expression ) | cast
   // | assignment_pattern_expression | streaming_concatenation
   // | sequence_method_call | this | $ | null

   BEGIN("primary");

   vlog_node_t head;
   switch (peek()) {
   case tTHIS:
   case tSUPER:
      head = p_index_select(p_member_select(p_implicit_class_handle()));
      break;
   case tID:
      if (peek_scope() == 0 && is_let(peek_reference())) {
         head = p_let_expression();
         break;
      }
      else if (scan_process_scope()) {
         head = p_process_member();
         break;
      }
      else if (peek_scope() && peek_nth(peek_scope() + 1) == tNEW) {
         vlog_symtab_used(symtab, peek_ident(1), &state.last_loc);
         // Object of a class derived from that of the target
         head = p_typed_new();
         break;
      }

      switch (peek_nth(peek_scope() + 2)) {
      case tLPAREN:
      case tATTRBEGIN:
         head = p_subroutine_call(V_USER_FCALL);
         break;
      case tDOT:
         if (peek_scope())
            head = p_package_scoped_select();
         else if (peek_after_hier_name() == tLPAREN)
            head = p_subroutine_call(V_USER_FCALL);
         else
            head = p_select(p_identifier());
         break;
      case tLSQUARE:
         if (peek_scope())
            head = p_package_scoped_select();
         else if (scan_hier_index_call(false))
            head = p_subroutine_call(V_USER_FCALL);
         else
            head = p_select(p_identifier());
         break;
      case tTICK:
         {
            vlog_node_t d = peek_reference();
            if (d != NULL && is_data_type(d)) {
               if (peek_nth(peek_scope() + 3) == tLBRACE)
                  return p_assignment_pattern_expression(NULL);
               else
                  return p_cast(NULL);
            }
         }
         // Fall-through
      default:
         if (scan_class_function())
            head = p_subroutine_call(V_USER_FCALL);
         else if (peek_scope())
            head = p_package_scoped_select();
         else
            head = p_select(p_identifier());
         break;
      }
      break;
   case tSIGNED:
   case tUNSIGNED:
   case tCONST:
   case tSTRINGK:
   case tBIT:
   case tLOGIC:
   case tREG:
   case tBYTE:
   case tSHORTINT:
   case tSVINT:
   case tLONGINT:
   case tINTEGER:
   case tTIME:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
      return p_cast(NULL);
   case tTYPE:
      if (peek_after_type_reference() == tTICK)
         return p_cast(NULL);
      else
         return p_type_comparison();
   case tSTRING:
   case tNUMBER:
   case tUNSNUM:
   case tREAL:
      head = p_primary_literal();
      break;
   case tTIMELIT:
      {
         // In units of the current time scale
         const double value = p_time_value();

         head = vlog_new(V_REAL);
         vlog_set_dval(head, value / time_scale);
         vlog_set_loc(head, CURRENT_LOC);
      }
      break;
   case tSYSTASK:
      head = scale_time_function(p_subroutine_call(V_SYS_FCALL));
      break;
   case tLPAREN:
      return p_parenthesised_expression(NULL);
   case tLBRACE:
      {
         consume(tLBRACE);

         if (scan(tSHIFTLL, tSHIFTRL)) {
            head = p_streaming_concatenation(false);
            break;
         }

         if (optional(tRBRACE)) {
            head = vlog_new(V_CONCAT);   // Empty queue
            vlog_set_loc(head, CURRENT_LOC);
            break;
         }

         vlog_node_t head2 = p_expression();
         if (peek() == tLBRACE)
            head = p_multiple_concatenation(head2);
         else
            head = p_concatenation(head2);

         if (peek() == tLSQUARE) {
            switch (peek_nth(2)) {
            case tTIMES:
            case tPLUS:
            case tEQ:
            case tIFIMPL:
               break;   // Repetition in property
            default:
               head = p_concatenation_select(head);
            }
         }
      }
      break;
   case tNULL:
      consume(tNULL);
      head =  vlog_new(V_NULL);
      vlog_set_loc(head, CURRENT_LOC);
      break;
   case tTICK:
      head = p_assignment_pattern_expression(NULL);
      break;
   case tDOLLAR:
      return p_last_index();
   default:
      one_of(tID, tSTRING, tNUMBER, tUNSNUM, tREAL, tSYSTASK, tLPAREN,
             tLBRACE, tNULL, tTICK);
      head = p_select(error_marker());
      break;
   }

   // The result of a function may be an array with methods and elements
   if (scan(tDOT, tLSQUARE)) {
      switch (vlog_kind(head)) {
      case V_USER_FCALL:
         if (!vlog_has_ref(head))
            break;
         // Fall-through
      case V_ARRAY_METHOD:
      case V_METHOD_CALL:
         if (vlog_is_dynamic(head)
             || (peek() == tDOT
                 && (vlog_is_string(head) || is_class(vlog_get_type(head)))))
            head = p_index_select(p_member_select(head));
         break;
      default:
         break;
      }
   }

   if (peek() == tTICK && peek_nth(2) == tLPAREN)
      return p_cast(head);
   else
      return head;
}

static vlog_binary_t p_binary_operator(void)
{
   // + | - | * | / | % | == | != | === | !== | ==? | !=? | && | ||
   //  | ** | < | <= | > | >= | & | | | ^ | ^~ | ~^ | >> | <<
   //  | >>> | <<< | -> | <->

   BEGIN("binary operator");

   switch (one_of(tBAR, tPLUS, tAMP, tCASEEQ, tCASENEQ, tLOGOR,
                  tLOGEQ, tLOGNEQ, tDBLAMP, tSHIFTLL, tSHIFTRL,
                  tSHIFTLA, tSHIFTRA, tLT, tGT, tLE, tGE, tMINUS,
                  tTIMES, tOVER, tPERCENT, tPOWER, tCARET, tTILDECARET,
                  tTILDEAMP, tTILDEBAR, tWILDEQ, tWILDNEQ)) {
   case tWILDEQ:     return V_BINARY_WILD_EQ;
   case tWILDNEQ:    return V_BINARY_WILD_NEQ;
   case tBAR:        return V_BINARY_OR;
   case tAMP:        return V_BINARY_AND;
   case tCASEEQ:     return V_BINARY_CASE_EQ;
   case tCASENEQ:    return V_BINARY_CASE_NEQ;
   case tLOGEQ:      return V_BINARY_LOG_EQ;
   case tLOGNEQ:     return V_BINARY_LOG_NEQ;
   case tLOGOR:      return V_BINARY_LOG_OR;
   case tDBLAMP:     return V_BINARY_LOG_AND;
   case tSHIFTLL:    return V_BINARY_SHIFT_LL;
   case tSHIFTRL:    return V_BINARY_SHIFT_RL;
   case tSHIFTLA:    return V_BINARY_SHIFT_LA;
   case tSHIFTRA:    return V_BINARY_SHIFT_RA;
   case tLT:         return V_BINARY_LT;
   case tGT:         return V_BINARY_GT;
   case tLE:         return V_BINARY_LEQ;
   case tGE:         return V_BINARY_GEQ;
   case tMINUS:      return V_BINARY_MINUS;
   case tTIMES:      return V_BINARY_TIMES;
   case tOVER:       return V_BINARY_DIVIDE;
   case tPERCENT:    return V_BINARY_MOD;
   case tPOWER:      return V_BINARY_EXP;
   case tCARET:      return V_BINARY_XOR;
   case tTILDECARET: return V_BINARY_XNOR;
   case tTILDEAMP:
      rule_at(&state.last_loc, "the ~& operator should have only one operand");
      return V_BINARY_NAND;
   case tTILDEBAR:
      rule_at(&state.last_loc, "the ~| operator should have only one operand");
      return V_BINARY_NOR;
   case tPLUS:
   default:          return V_BINARY_PLUS;
   }
}

static vlog_unary_t p_unary_operator(void)
{
   // + | - | ! | ~ | & | ~& | | | ~| | ^ | ~^ | ^~

   BEGIN("unary operator");

   switch (one_of(tMINUS, tPLUS, tTILDE, tBANG, tAMP, tBAR, tCARET,
                  tTILDEAMP, tTILDEBAR, tTILDECARET)) {
   case tMINUS:      return V_UNARY_NEG;
   case tTILDE:      return V_UNARY_BITNEG;
   case tBANG:       return V_UNARY_NOT;
   case tAMP:        return V_UNARY_AND;
   case tBAR:        return V_UNARY_OR;
   case tCARET:      return V_UNARY_XOR;
   case tTILDEAMP:   return V_UNARY_NAND;
   case tTILDEBAR:   return V_UNARY_NOR;
   case tTILDECARET: return V_UNARY_XNOR;
   case tPLUS:
   default:          return V_UNARY_IDENTITY;
   }
}

static vlog_incdec_t p_inc_or_dec_operator(void)
{
   // ++ | --

   BEGIN("inc or dec operator");

   switch (one_of(tPLUSPLUS, tMINUSMINUS)) {
   case tMINUSMINUS: return V_INCDEC_MINUS;
   case tPLUSPLUS:
   default: return V_INCDEC_PLUS;
   }
}

static vlog_node_t p_inc_or_dec_expression(vlog_node_t head)
{
   // inc_or_dec_operator { attribute_instance } variable_lvalue
   //   | variable_lvalue { attribute_instance } inc_or_dec_operator

   BEGIN_WITH_HEAD("inc or dec expression", head);

   vlog_node_t v = vlog_new(head ? V_POSTFIX : V_PREFIX);
   vlog_set_subkind(v, p_inc_or_dec_operator());
   vlog_set_target(v, head ?: p_variable_lvalue());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_nonbinary_expression(void)
{
   // primary | unary_operator { attribute_instance } primary
   //   | inc_or_dec_expression | ( operator_assignment )
   //   | conditional_expression | inside_expression | tagged_union_expression

   if (peek() == tDOLLAR && index_prefix != NULL)
      return p_primary();

   switch (peek()) {
   case tTHIS:
   case tSUPER:
   case tID:
   case tSTRING:
   case tNUMBER:
   case tUNSNUM:
   case tREAL:
   case tTIMELIT:
   case tSYSTASK:
   case tLPAREN:
   case tLBRACE:
   case tNULL:
   case tTICK:
   case tSIGNED:
   case tUNSIGNED:
   case tCONST:
   case tSTRINGK:
   case tTYPE:
   case tBIT:
   case tLOGIC:
   case tREG:
   case tBYTE:
   case tSHORTINT:
   case tSVINT:
   case tLONGINT:
   case tINTEGER:
   case tTIME:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
      {
         const token_t token = peek();
         vlog_node_t head = p_primary();
         if ((token == tID || token == tTHIS || token == tSUPER)
             && scan(tPLUSPLUS, tMINUSMINUS))
            return p_inc_or_dec_expression(head);
         else
            return head;
      }
   case tMINUS:
   case tPLUS:
   case tTILDE:
   case tBANG:
   case tAMP:
   case tBAR:
   case tCARET:
   case tTILDEAMP:
   case tTILDEBAR:
   case tTILDECARET:
      {
         vlog_node_t v = vlog_new(V_UNARY);
         vlog_set_subkind(v, p_unary_operator());

         optional_attributes();

         vlog_set_value(v, p_primary());
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   case tPLUSPLUS:
   case tMINUSMINUS:
      return p_inc_or_dec_expression(NULL);
   default:
      one_of(tID, tSTRING, tNUMBER, tUNSNUM, tREAL, tSYSTASK, tLPAREN,
             tLBRACE, tNULL, tMINUS, tTILDE, tBANG, tAMP, tBAR, tCARET,
             tTILDEAMP, tTILDEBAR, tPLUSPLUS, tTILDECARET, tMINUSMINUS);
      return p_select(error_marker());
   }
}

static vlog_node_t p_conditional_expression(vlog_node_t head, vlog_node_t dt)
{
   // cond_predicate ? { attribute_instance } expression : expression

   BEGIN_WITH_HEAD("conditional expression", head);

   vlog_node_t v = vlog_new(V_COND_EXPR);
   vlog_set_value(v, head);

   consume(tQUESTION);

   optional_attributes();

   vlog_set_left(v, p_pattern_or_expression(dt));

   consume(tCOLON);

   vlog_set_right(v, p_pattern_or_expression(dt));

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool peek_binary_operator(int *prec)
{
   // See LRM 1800-2017 section 11.3.2 for operator precedence table

   switch (peek()) {
   case tPOWER:      *prec = 12; return true;
   case tTIMES:
   case tOVER:
   case tPERCENT:    *prec = 11; return true;
   case tPLUS:
   case tMINUS:      *prec = 10; return true;
   case tSHIFTLL:
   case tSHIFTRL:
   case tSHIFTLA:
   case tSHIFTRA:    *prec = 9;  return true;
   case tIFIMPL:     *prec = 0;  return true;
   case tLT:
      *prec = peek_nth(2) == tIFIMPL ? 0 : 8;   // The operator <->
      return true;
   case tGT:
   case tLE:
   case tGE:
   case tINSIDE:     *prec = 8;  return true;
   case tWILDEQ:
   case tWILDNEQ:
   case tCASEEQ:
   case tCASENEQ:
   case tLOGEQ:
   case tLOGNEQ:     *prec = 7;  return true;
   case tTILDEAMP:
   case tAMP:        *prec = 6;  return true;
   case tTILDECARET:
   case tCARET:      *prec = 5;  return true;
   case tTILDEBAR:
   case tBAR:        *prec = 4;  return true;
   case tDBLAMP:     *prec = 3;  return true;
   case tLOGOR:      *prec = 2;  return true;
   case tQUESTION:   *prec = 1;  return true;
   default:
      return false;
   }
}

static vlog_node_t p_value_range(void)
{
   // expression | [ expression : expression ] | [ $ : expression ]
   //   | [ expression : $ ]

   BEGIN("value range");

   if (!optional(tLSQUARE))
      return p_expression();

   vlog_node_t v = vlog_new(V_VALUE_RANGE);

   if (optional(tDOLLAR))
      vlog_set_left(v, vlog_new(V_EMPTY));
   else
      vlog_set_left(v, p_expression());

   consume(tCOLON);

   if (optional(tDOLLAR))
      vlog_set_right(v, vlog_new(V_EMPTY));
   else
      vlog_set_right(v, p_expression());

   consume(tRSQUARE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_inside_expression(vlog_node_t head)
{
   // expression inside { range_list }

   BEGIN_WITH_HEAD("inside expression", head);

   vlog_node_t v = vlog_new(V_INSIDE);
   vlog_set_value(v, head);

   consume(tINSIDE);
   consume(tLBRACE);

   do {
      vlog_add_param(v, p_value_range());
   } while (optional(tCOMMA));

   consume(tRBRACE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t make_logical_not(vlog_node_t value)
{
   vlog_node_t v = vlog_new(V_UNARY);
   vlog_set_subkind(v, V_UNARY_NOT);
   vlog_set_value(v, value);
   vlog_set_loc(v, vlog_loc(value));
   return v;
}

static vlog_node_t p_implication(vlog_node_t lhs)
{
   // expression -> expression | expression <-> expression
   //
   // Same as !a || b and !a == !b, see 1800-2023 section 11.4.7

   BEGIN_WITH_HEAD("implication", lhs);

   const bool equiv = optional(tLT);
   consume(tIFIMPL);

   optional_attributes();

   vlog_node_t head = p_nonbinary_expression();
   vlog_node_t rhs = p_binary_expression(head, 0, NULL);   // Right to left

   vlog_node_t v = vlog_new(V_BINARY);
   vlog_set_subkind(v, equiv ? V_BINARY_LOG_EQ : V_BINARY_LOG_OR);
   vlog_set_left(v, make_logical_not(lhs));
   vlog_set_right(v, equiv ? make_logical_not(rhs) : rhs);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_binary_expression(vlog_node_t lhs, int min_prec,
                                       vlog_node_t dt)
{
   // Precedence climbing method, see
   //    https://en.wikipedia.org/wiki/Operator-precedence_parser

   const bool save_plain = plain_instance;
   plain_instance = false;

   int prec1;
   while (peek_binary_operator(&prec1) && prec1 >= min_prec) {
      if (peek() == tQUESTION)
         lhs = p_conditional_expression(lhs, dt);
      else if (peek() == tINSIDE)
         lhs = p_inside_expression(lhs);
      else if (prec1 == 0)
         lhs = p_implication(lhs);
      else {
         vlog_node_t v = vlog_new(V_BINARY);
         vlog_set_subkind(v, p_binary_operator());
         vlog_set_left(v, lhs);

         optional_attributes();

         vlog_node_t rhs = p_nonbinary_expression();

         int prec2;
         while (peek_binary_operator(&prec2) && prec2 > prec1)
            rhs = p_binary_expression(rhs, prec1 + (prec2 > prec1), NULL);

         vlog_set_right(v, rhs);
         vlog_set_loc(v, CURRENT_LOC);
         lhs = v;
      }
   }

   plain_instance = save_plain;
   return lhs;
}

static vlog_node_t p_expression(void)
{
   // primary | unary_operator { attribute_instance } primary
   //   | inc_or_dec_expression | ( operator_assignment )
   //   | expression binary_operator { attribute_instance } expression
   //   | conditional_expression | inside_expression | tagged_union_expression

   BEGIN("expression");

   vlog_node_t head = p_nonbinary_expression();
   return p_binary_expression(head, 0, NULL);
}

static void p_event_expression(vlog_node_t ctrl)
{
   // [ edge_identifier ] expression [ iff expression ]
   //   | sequence_instance [ iff expression ]
   //   | event_expression or event_expression
   //   | event_expression , event_expression
   //   | ( event_expression )

   BEGIN("event expression");

   do {
      if (optional(tLPAREN)) {
         p_event_expression(ctrl);
         consume(tRPAREN);
      }
      else {
         vlog_node_t v = vlog_new(V_EVENT);

         if (optional(tPOSEDGE))
            vlog_set_subkind(v, V_EVENT_POSEDGE);
         else if (optional(tNEGEDGE))
            vlog_set_subkind(v, V_EVENT_NEGEDGE);
         else if (optional(tEDGE))
            vlog_set_subkind(v, V_EVENT_EDGE);
         else
            vlog_set_subkind(v, V_EVENT_LEVEL);

         vlog_set_value(v, p_expression());

         if (optional(tIFF))
            vlog_add_param(v, p_expression());

         vlog_set_loc(v, CURRENT_LOC);

         vlog_add_param(ctrl, v);
      }
   } while (optional(tOR) || optional(tCOMMA));
}

static vlog_node_t p_cond_predicate(void)
{
   // expression_or_cond_pattern { &&& expression_or_cond_pattern }

   BEGIN("cond predicate");

   return p_expression();
}

static vlog_node_t p_event_control(void)
{
   // @ hierarchical_event_identifier | @ ( event_expression )
   //    | @* | @ (*) | @ ps_or_hierarchical_sequence_identifier

   BEGIN("event control");

   consume(tAT);

   vlog_node_t v = vlog_new(V_EVENT_CONTROL);

   if (peek() == tID) {
      vlog_node_t e = vlog_new(V_EVENT);
      vlog_set_subkind(e, V_EVENT_LEVEL);

      if (peek_scope())
         vlog_set_value(e, p_package_scoped_select());
      else
         vlog_set_value(e, p_select(p_identifier()));

      vlog_set_loc(e, vlog_loc(vlog_value(e)));
      vlog_add_param(v, e);

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   switch (one_of(tID, tLPAREN, tTIMES, tPARENSTAR, tATTRBEGIN)) {
   case tATTRBEGIN:
      consume(tRPAREN);   // Lexing ambiguity
      break;
   case tLPAREN:
      if (peek() == tATTREND)
         consume(tATTREND);   // Lexing ambiguity
      else if (peek() == tTIMES) {
         consume(tTIMES);   // Comment or line break inside the parentheses
         consume(tRPAREN);
      }
      else {
         p_event_expression(v);
         consume(tRPAREN);
      }
      break;
   case tTIMES:
   case tPARENSTAR:
      break;
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool may_be_real(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_REAL:
   case V_SYS_FCALL:
      return true;
   case V_REF:
   case V_HIER_REF:
      if (!vlog_has_ref(v))
         return true;
      else if (vlog_kind(vlog_ref(v)) == V_SPECPARAM)
         return may_be_real(vlog_value(vlog_ref(v)));
      // Fall-through
   case V_BIT_SELECT:
   case V_MEMBER_REF:
   case V_USER_FCALL:
   case V_CAST:
      {
         vlog_node_t type = vlog_get_type(v);
         if (type == NULL)
            return false;
         else if (vlog_kind(type) == V_TYPE_DECL)
            return true;   // Depends on a type parameter
         else if (vlog_kind(type) != V_DATA_TYPE)
            return false;

         switch (vlog_subkind(type)) {
         case DT_REAL:
         case DT_SHORTREAL:
         case DT_REALTIME:
            return true;
         case DT_IMPLICIT:
            // Type of a parameter is the type of its value
            return vlog_kind(v) == V_REF && vlog_ranges(type) == 0
               && (vlog_kind(vlog_ref(v)) == V_PARAM_DECL
                   || vlog_kind(vlog_ref(v)) == V_LOCALPARAM);
         default:
            return false;
         }
      }
   case V_BINARY:
      return may_be_real(vlog_left(v)) || may_be_real(vlog_right(v));
   case V_UNARY:
   case V_MIN_TYP_MAX:
      return may_be_real(vlog_value(v));
   case V_OP_ASSIGN:
      return may_be_real(vlog_target(v));
   case V_COND_EXPR:
      return may_be_real(vlog_left(v)) || may_be_real(vlog_right(v));
   default:
      return false;
   }
}

static vlog_node_t scale_time(vlog_node_t v, uint64_t factor)
{
   const jit_scalar_t scale = { .integer = factor };
   const jit_scalar_t zero = { .integer = 0 };

   vlog_node_t k = vlog_new(V_NUMBER);
   vlog_set_number(k, number_from_jit(64, false, scale, zero));
   vlog_set_loc(k, vlog_loc(v));

   vlog_node_t mul = vlog_new(V_BINARY);
   vlog_set_subkind(mul, V_BINARY_TIMES);
   vlog_set_left(mul, v);
   vlog_set_right(mul, k);
   vlog_set_loc(mul, vlog_loc(v));
   return mul;
}

static vlog_node_t scale_delay(vlog_node_t v)
{
   // Delays are counted in femtoseconds but an expression is written in
   // units of the current `timescale

   if (time_scale == 1)
      return v;

   if (vlog_kind(v) == V_REAL) {
      vlog_node_t n = vlog_new(V_REAL);
      vlog_set_dval(n, scale_real_time(vlog_dval(v)));
      vlog_set_loc(n, vlog_loc(v));
      return n;
   }

   if (vlog_kind(v) == V_NUMBER && number_is_defined(vlog_number(v))) {
      int64_t value;
      if (__builtin_mul_overflow(number_integer(vlog_number(v)), time_scale,
                                 &value))
         error_at(vlog_loc(v), "time value cannot be represented");

      vlog_node_t n = vlog_new(V_NUMBER);
      vlog_set_number(n, number_from_int(value));
      vlog_set_loc(n, vlog_loc(v));
      return n;
   }

   const uint64_t prec = get_time_precision();
   if (!may_be_real(v) || time_scale % prec != 0)
      return scale_time(v, time_scale);

   // Conversion to an integer rounds the delay to the time precision
   vlog_node_t cast = vlog_new(V_CAST);
   vlog_set_type(cast, make_integer_atom_type(DT_LONGINT));
   vlog_set_value(cast, scale_time(v, time_scale / prec));
   vlog_set_loc(cast, vlog_loc(v));

   return scale_time(cast, prec);
}

static vlog_node_t split_joined_delay(void)
{
   // The lexer reads the delay and the based number in "#1 'h12" as one
   // token but a delay without parentheses is an unsigned number

   if (peek() != tNUMBER)
      return NULL;

   tokenq_t *t = &(state.tokenq[state.tokenq_tail]);
   char *based = strchr(t->lval.str, '\'');
   if (based == NULL || based == t->lval.str)
      return NULL;

   char *digits LOCAL = xstrndup(t->lval.str, based - t->lval.str);
   memmove(t->lval.str, based, strlen(based) + 1);

   size_t len = strlen(digits);
   while (len > 0 && isspace_iso88591(digits[len - 1]))
      digits[--len] = '\0';

   vlog_node_t v = vlog_new(V_NUMBER);
   vlog_set_number(v, number_new(digits, &(t->loc)));
   vlog_set_loc(v, &(t->loc));
   return v;
}

static vlog_node_t p_delay_value(void)
{
   // unsigned_number | real_number | ps_identifier | time_literal | 1step

   BEGIN("delay value");

   switch (peek()) {
   case tREAL:
      {
         vlog_node_t v = p_real_number();
         vlog_set_dval(v, scale_real_time(vlog_dval(v)));
         return v;
      }
   case tID:
      {
         if (peek_scope())
            return scale_delay(p_package_scoped_select());

         return scale_delay(make_reference(p_identifier()));
      }
   case tTIMELIT:
      {
         const uint64_t value = p_time_value();

         vlog_node_t v = vlog_new(V_NUMBER);
         vlog_set_number(v, number_from_int(value));
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   case tONESTEP:
      {
         consume(tONESTEP);
         parse_error(CURRENT_LOC, "sorry, the delay 1step is not supported");

         vlog_node_t v = vlog_new(V_NUMBER);
         vlog_set_number(v, number_from_int(0));
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   case tUNSNUM:
      {
         consume(tUNSNUM);

         uint64_t value = 0;
         for (const char *p = state.last_lval.str; *p; p++) {
            if (*p != '_') {
               value *= 10;
               value += (*p - '0');
            }
         }

         free(state.last_lval.str);

         if (__builtin_mul_overflow(value, time_scale, &value))
            error_at(&state.last_loc, "time value cannot be represented");

         vlog_node_t v = vlog_new(V_NUMBER);
         vlog_set_number(v, number_from_int(value));
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   default:
      {
         vlog_node_t v = split_joined_delay();
         if (v != NULL)
            return scale_delay(v);

         return p_unsigned_number();
      }
   }
}

static vlog_node_t p_delay_control(void)
{
   // # delay_value | # ( mintypmax_expression )

   BEGIN("delay control");

   consume(tHASH);

   vlog_node_t v = vlog_new(V_DELAY_CONTROL);

   if (peek() != tLPAREN)
      vlog_set_value(v, p_delay_value());
   else
      vlog_set_value(v, scale_delay(p_mintypmax_expression(NULL)));

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_delay3(void)
{
   // # delay_value | # ( mintypmax_expression [ , mintypmax_expression
   //   [ , mintypmax_expression ] ] )

   BEGIN("delay3");

   consume(tHASH);

   vlog_node_t v = vlog_new(V_DELAY_CONTROL);

   if (peek() != tLPAREN)
      vlog_set_value(v, p_delay_value());
   else {
      consume(tLPAREN);

      // The rise delay is the value and the fall and turn-off delays
      // are parameters
      vlog_set_value(v, scale_delay(p_mintypmax_expression(NULL)));

      for (int i = 0; i < 2 && optional(tCOMMA); i++)
         vlog_add_param(v, scale_delay(p_mintypmax_expression(NULL)));

      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_delay2(void)
{
   // # delay_value | # ( mintypmax_expression [ , mintypmax_expression ] )

   BEGIN("delay2");

   consume(tHASH);

   vlog_node_t v = vlog_new(V_DELAY_CONTROL);

   if (peek() != tLPAREN)
      vlog_set_value(v, p_delay_value());
   else {
      consume(tLPAREN);

      vlog_set_value(v, scale_delay(p_mintypmax_expression(NULL)));

      if (optional(tCOMMA))
         vlog_add_param(v, scale_delay(p_mintypmax_expression(NULL)));

      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t wait_statement(vlog_node_t ctrl)
{
   if (vlog_kind(ctrl) == V_REPEAT)
      return ctrl;

   vlog_node_t v = vlog_new(V_TIMING);
   vlog_set_value(v, ctrl);
   vlog_set_loc(v, vlog_loc(ctrl));
   return v;
}

static vlog_node_t p_delay_or_event_control(void)
{
   // delay_control | event_control | repeat ( expression ) event_control

   BEGIN("delay or event control");

   switch (peek()) {
   case tAT:
      return p_event_control();
   case tREPEAT:
      {
         vlog_node_t v = vlog_new(V_REPEAT);

         consume(tREPEAT);
         consume(tLPAREN);
         vlog_set_value(v, p_expression());
         consume(tRPAREN);

         vlog_add_stmt(v, wait_statement(p_event_control()));

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   default:
      return p_delay_control();
   }
}

static bool is_constant_value(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
   case V_REAL:
   case V_STRING:
      return true;
   default:
      return false;
   }
}

static vlog_node_t save_value(vlog_node_t block, vlog_node_t type,
                              vlog_node_t value)
{
   // Declare a variable for a value that is used later in the block and
   // return a reference to it

   vlog_node_t d = vlog_new(V_LOCAL_DECL);
   vlog_set_ident(d, ident_new("value"));
   vlog_set_type(d, type);
   vlog_set_flags(d, VLOG_F_AUTOMATIC);
   vlog_set_value(d, value);
   vlog_set_loc(d, vlog_loc(value));

   vlog_add_decl(block, d);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_ident(ref, vlog_ident(d));
   vlog_set_ref(ref, d);
   vlog_set_loc(ref, vlog_loc(value));
   return ref;
}

static vlog_node_t save_index(vlog_node_t block, vlog_node_t index)
{
   if (is_constant_value(index))
      return index;
   else if (vlog_kind(index) == V_REF && vlog_has_ref(index)) {
      switch (vlog_kind(vlog_ref(index))) {
      case V_PARAM_DECL:
      case V_LOCALPARAM:
      case V_GENVAR_DECL:
         return index;
      default:
         break;
      }
   }

   vlog_node_t type = make_integer_atom_type(DT_INTEGER);
   vlog_set_flags(type, VLOG_F_SIGNED);

   return save_value(block, type, index);
}

static vlog_node_t save_count(vlog_node_t block, vlog_node_t count)
{
   // The number of events may need more bits than an integer and must
   // remain positive if the expression is unsigned

   if (is_constant_value(count))
      return count;

   vlog_node_t left = vlog_new(V_NUMBER);
   vlog_set_number(left, number_from_int(127));

   vlog_node_t right = vlog_new(V_NUMBER);
   vlog_set_number(right, number_from_int(0));

   vlog_node_t dim = vlog_new(V_DIMENSION);
   vlog_set_subkind(dim, V_DIM_PACKED);
   vlog_set_left(dim, left);
   vlog_set_right(dim, right);

   vlog_node_t type = logic_type();
   vlog_set_flags(type, VLOG_F_SIGNED);
   vlog_add_range(type, dim);

   return save_value(block, type, count);
}

static void save_indexes(vlog_node_t block, vlog_node_t v)
{
   // The indexes in the target of a non-blocking assignment are evaluated
   // when the statement is executed

   switch (vlog_kind(v)) {
   case V_BIT_SELECT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            vlog_set_param(v, i, save_index(block, vlog_param(v, i)));

         save_indexes(block, vlog_value(v));
      }
      break;
   case V_PART_SELECT:
      if (vlog_subkind(v) != V_RANGE_CONST)
         vlog_set_left(v, save_index(block, vlog_left(v)));

      save_indexes(block, vlog_value(v));
      break;
   case V_MEMBER_REF:
      save_indexes(block, vlog_value(v));
      break;
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            save_indexes(block, vlog_param(v, i));
      }
      break;
   default:
      break;
   }
}

static vlog_node_t save_right_side(vlog_node_t block, vlog_node_t lhs,
                                   vlog_node_t value)
{
   // Save the value of the right hand side of an assignment that is made
   // later in a variable with the type of the target

   if (is_constant_value(value))
      return value;

   const vlog_shape_t s = vlog_shape_of(lhs);
   if (s.decl != NULL && vlog_has_dynamic_dims(s.decl)
       && (vlog_shape_unpacked(s) > 0 || vlog_is_element(lhs))) {
      vlog_node_t ref = save_value(block, vlog_value_type(lhs), value);
      vlog_expand_dimensions(vlog_ref(ref));
      return ref;
   }

   vlog_node_t prefix = lhs;
   int nselects = 0;
   if (vlog_kind(lhs) == V_BIT_SELECT) {
      prefix = vlog_value(lhs);
      nselects = vlog_params(lhs);
   }

   switch (vlog_kind(prefix)) {
   case V_REF:
   case V_MEMBER_REF:
   case V_HIER_REF:
      if (vlog_has_ref(prefix)) {
         vlog_node_t d = vlog_ref(prefix);
         switch (vlog_kind(d)) {
         case V_VAR_DECL:
         case V_NET_DECL:
         case V_LOCAL_DECL:
         case V_TF_PORT_DECL:
         case V_PORT_DECL:
            {
               const int nranges = vlog_ranges(d);
               if (nselects > nranges)
                  break;

               vlog_node_t ref = save_value(block, vlog_type(d), value);
               for (int i = nselects; i < nranges; i++)
                  vlog_add_range(vlog_ref(ref), vlog_range(d, i));

               return ref;
            }
         default:
            break;
         }
      }
      break;
   default:
      break;
   }

   // Select of a vector or concatenation
   vlog_node_t bits = vlog_new(V_SYS_FCALL);
   vlog_set_ident(bits, well_known(W_DLR_BITS));
   vlog_set_subkind(bits, V_SYSTF_BITS);
   vlog_add_param(bits, lhs);
   vlog_set_loc(bits, vlog_loc(lhs));

   vlog_node_t one = vlog_new(V_NUMBER);
   vlog_set_number(one, number_from_int(1));
   vlog_set_loc(one, vlog_loc(lhs));

   vlog_node_t left = vlog_new(V_BINARY);
   vlog_set_subkind(left, V_BINARY_MINUS);
   vlog_set_left(left, bits);
   vlog_set_right(left, one);
   vlog_set_loc(left, vlog_loc(lhs));

   vlog_node_t right = vlog_new(V_NUMBER);
   vlog_set_number(right, number_from_int(0));
   vlog_set_loc(right, vlog_loc(lhs));

   vlog_node_t dim = vlog_new(V_DIMENSION);
   vlog_set_subkind(dim, V_DIM_PACKED);
   vlog_set_left(dim, left);
   vlog_set_right(dim, right);
   vlog_set_loc(dim, vlog_loc(lhs));

   vlog_node_t type = logic_type();
   vlog_add_range(type, dim);
   vlog_set_loc(type, vlog_loc(lhs));

   return save_value(block, type, value);
}

static void fork_after_event(vlog_node_t block, vlog_node_t ctrl,
                             vlog_node_t action)
{
   // Execute a non-blocking statement in a new process that waits for an
   // event control

   if (vlog_kind(ctrl) == V_REPEAT)
      vlog_set_value(ctrl, save_count(block, vlog_value(ctrl)));

   vlog_node_t body = vlog_new(V_SEQ_BLOCK);
   vlog_add_stmt(body, wait_statement(ctrl));
   vlog_add_stmt(body, action);
   vlog_set_loc(body, vlog_loc(action));

   vlog_node_t f = vlog_new(V_FORK);
   vlog_set_subkind(f, V_JOIN_NONE);
   vlog_add_stmt(f, body);
   vlog_set_loc(f, vlog_loc(action));

   vlog_add_stmt(block, f);
}

static vlog_node_t p_variable_lvalue(void)
{
   // [ implicit_class_handle . | package_scope ]
   //      hierarchical_variable_identifier select
   //   | { variable_lvalue { , variable_lvalue } }
   //   | [ assignment_pattern_expression_type ]
   //      assignment_pattern_variable_lvalue
   //   | streaming_concatenation

   BEGIN("variable lvalue");

   if (optional(tLBRACE)) {
      if (scan(tSHIFTLL, tSHIFTRL))
         return p_streaming_concatenation(true);

      vlog_node_t v = vlog_new(V_CONCAT);

      do {
         vlog_add_param(v, p_variable_lvalue());
      } while (optional(tCOMMA));

      consume(tRBRACE);

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }
   else {
      vlog_node_t v;
      if (scan(tTHIS, tSUPER)) {
         vlog_node_t object = p_implicit_class_handle();
         if (peek() != tDOT)
            parse_error(&state.last_loc, "this cannot be assigned");

         v = p_index_select(p_member_select(object));
      }
      else if (peek_scope())
         v = p_package_scoped_select();
      else
         v = p_select(p_identifier());

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }
}

static vlog_node_t p_net_lvalue(void)
{
   // ps_or_hierarchical_net_identifier constant_select
   //   | { net_lvalue { , net_lvalue } }
   //   | [ assignment_pattern_expression_type ] assignment_pattern_net_lvalue

   BEGIN("net lvalue");

   if (optional(tLBRACE)) {
      if (scan(tSHIFTLL, tSHIFTRL))
         return p_streaming_concatenation(true);

      vlog_node_t v = vlog_new(V_CONCAT);

      do {
         vlog_add_param(v, p_net_lvalue());
      } while (optional(tCOMMA));

      consume(tRBRACE);

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }
   else {
      vlog_node_t v;
      if (peek_scope())
         v = p_package_scoped_select();
      else
         v = p_constant_select(p_identifier());

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }
}

static vlog_node_t p_driven_net(void)
{
   // An input port which has a driver in the module is coerced to an inout
   // port, see 1800-2023 section 23.3.3.1

   vlog_node_t v = p_net_lvalue();

   vlog_node_t mod = vlog_symtab_module(symtab);
   if (mod == NULL)
      return v;

   const int nparams = vlog_kind(v) == V_CONCAT ? vlog_params(v) : 1;
   for (int i = 0; i < nparams; i++) {
      vlog_node_t ref = vlog_kind(v) == V_CONCAT ? vlog_param(v, i) : v;
      while (vlog_kind(ref) == V_BIT_SELECT || vlog_kind(ref) == V_PART_SELECT
             || vlog_kind(ref) == V_MEMBER_REF)
         ref = vlog_value(ref);

      if (vlog_kind(ref) != V_REF || !vlog_has_ref(ref))
         continue;

      vlog_node_t port = vlog_ref(ref);
      if (vlog_kind(port) != V_PORT_DECL
          || vlog_subkind(port) != V_PORT_INPUT
          || vlog_has_value(port)
          || !vlog_is_net(port))
         continue;

      warn_at(vlog_loc(ref), "input port %pQ has a driver inside the module "
              "and is treated as an inout port", vlog_ident(port));

      vlog_set_subkind(port, V_PORT_INOUT);

      // It is still an input if it is connected to an expression
      vlog_set_flags(mod, VLOG_F_NO_DIR);
   }

   return v;
}

static vlog_node_t p_dynamic_array_new(vlog_node_t dt)
{
   // new [ expression ] [ ( expression ) ]

   BEGIN("dynamic array new");

   consume(tNEW);
   consume(tLSQUARE);

   vlog_node_t v = vlog_new(V_DYNAMIC_NEW);
   vlog_set_type(v, dt);
   vlog_set_left(v, p_expression());

   consume(tRSQUARE);

   if (optional(tLPAREN)) {
      vlog_set_value(v, p_pattern_or_expression(dt));
      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_assign_t p_assignment_operator(void)
{
   // = | += | -= | *= | /= | %= | &= | |= | ^= | <<= | >>= | <<<= | >>>=

   BEGIN("assignment operator");

   switch (one_of(tEQ, tPLUSEQ, tMINUSEQ, tTIMESEQ, tDIVEQ, tPERCENTEQ, tAMPEQ,
                  tBAREQ, tCARETEQ, tLSLEQ, tLSREQ, tASLEQ, tASREQ)) {
   case tPLUSEQ:    return V_ASSIGN_PLUS;
   case tMINUSEQ:   return V_ASSIGN_MINUS;
   case tTIMESEQ:   return V_ASSIGN_TIMES;
   case tDIVEQ:     return V_ASSIGN_DIVIDE;
   case tPERCENTEQ: return V_ASSIGN_MOD;
   case tAMPEQ:     return V_ASSIGN_AND;
   case tBAREQ:     return V_ASSIGN_OR;
   case tCARETEQ:   return V_ASSIGN_XOR;
   case tLSLEQ:     return V_ASSIGN_SHIFT_LL;
   case tLSREQ:     return V_ASSIGN_SHIFT_RL;
   case tASLEQ:     return V_ASSIGN_SHIFT_LA;
   case tASREQ:     return V_ASSIGN_SHIFT_RA;
   default:         return V_ASSIGN_EQUALS;
   }
}

static vlog_node_t p_operator_assignment(vlog_node_t lhs)
{
   // variable_lvalue assignment_operator expression

   BEGIN_WITH_HEAD("operator assignment", lhs);

   vlog_node_t v = vlog_new(V_OP_ASSIGN);
   vlog_set_subkind(v, p_assignment_operator());
   vlog_set_target(v, lhs);

   vlog_set_value(v, p_pattern_or_expression(lhs));

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_blocking_assignment(vlog_node_t lhs)
{
   // variable_lvalue = delay_or_event_control expression
   //   | nonrange_variable_lvalue = dynamic_array_new
   //   | [ implicit_class_handle . | class_scope | package_scope ]
   //         hierarchical_variable_identifier select = class_new
   //   | operator_assignment

   BEGIN_WITH_HEAD("blocking assignment", lhs);

   switch (peek()) {
   case tPLUSEQ:
   case tMINUSEQ:
   case tTIMESEQ:
   case tDIVEQ:
   case tPERCENTEQ:
   case tAMPEQ:
   case tBAREQ:
   case tCARETEQ:
   case tLSLEQ:
   case tLSREQ:
   case tASLEQ:
   case tASREQ:
      return p_operator_assignment(lhs);
   }

   consume(tEQ);

   vlog_node_t v = vlog_new(V_BASSIGN), ctrl = NULL;
   vlog_set_target(v, lhs);

   switch (peek()) {
   case tNEW:
      if (peek_nth(2) == tLSQUARE)
         vlog_set_value(v, p_dynamic_array_new(vlog_value_type(lhs)));
      else
         vlog_set_value(v, p_class_new(vlog_get_type(lhs)));
      break;
   case tTICK:
      vlog_set_value(v, p_pattern_or_expression(lhs));
      break;
   case tHASH:
   case tAT:
   case tREPEAT:
      ctrl = p_delay_or_event_control();
      // Fall-through
   default:
      vlog_set_value(v, p_pattern_or_expression(lhs));
      check_concat_sizes(lhs, vlog_value(v));
      break;
   }

   vlog_set_loc(v, CURRENT_LOC);

   if (ctrl == NULL)
      return v;
   else if (vlog_kind(ctrl) == V_DELAY_CONTROL
            && is_constant_value(vlog_value(v))) {
      vlog_set_delay(v, ctrl);
      return v;
   }

   // The right hand side is evaluated before the delay or event control,
   // see 1800-2023 section 9.4.5
   vlog_node_t b = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(b, CURRENT_LOC);
   vlog_set_value(v, save_right_side(b, lhs, vlog_value(v)));
   vlog_add_stmt(b, wait_statement(ctrl));
   vlog_add_stmt(b, v);
   return b;
}

static void check_static_init_cb(vlog_node_t v, void *context);

static void store_nonblocking_target(vlog_node_t v)
{
   // A static variable which is updated later must be stored in the module
   // as a signal: it is also left in the scope where it is declared

   if (!vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) != V_LOCAL_DECL || (vlog_flags(d) & VLOG_F_AUTOMATIC))
      return;

   vlog_node_t scope = vlog_symtab_static_scope(symtab) ?: unit_node;
   assert(scope != NULL);

   if (vlog_has_value(d))
      vlog_visit(vlog_value(d), check_static_init_cb, NULL);

   if (vlog_symtab_in_package(symtab))
      vlog_set_flags(d, VLOG_F_PACKAGE);

   vlog_change_kind(d, V_VAR_DECL);
   vlog_set_ident(d, unique_name(istr(vlog_ident(d)), vlog_loc(d)));
   vlog_add_decl(scope, d);
}

static void mark_nonblocking_target(vlog_node_t v)
{
   // Ignore names used in the indexes

   switch (vlog_kind(v)) {
   case V_REF:
      store_nonblocking_target(v);
      break;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      if (vlog_has_value(v))
         mark_nonblocking_target(vlog_value(v));
      break;
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            mark_nonblocking_target(vlog_param(v, i));
      }
      break;
   default:
      break;
   }
}

static void automatic_event_cb(vlog_node_t v, void *context)
{
   // See 1800-2023 section 6.21

   if (!vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) == V_LOCAL_DECL && !(vlog_flags(d) & VLOG_F_STATIC)
       && !vlog_has_objects(d))
      rule_at(vlog_loc(v), "automatic variable %pQ should not be used in the "
              "event control of a non-blocking assignment", vlog_ident(v));
}

static vlog_node_t p_nonblocking_assignment(vlog_node_t lhs)
{
   // variable_lvalue <= [ delay_or_event_control ] expression

   BEGIN_WITH_HEAD("non-blocking assignment", lhs);

   consume(tLE);

   mark_nonblocking_target(lhs);

   vlog_node_t v = vlog_new(V_NBASSIGN);
   vlog_set_target(v, lhs);

   vlog_node_t ctrl = NULL;
   if (scan(tHASH, tAT, tREPEAT))
      ctrl = p_delay_or_event_control();

   vlog_set_value(v, p_pattern_or_expression(lhs));
   check_concat_sizes(lhs, vlog_value(v));

   vlog_set_loc(v, CURRENT_LOC);

   if (ctrl == NULL)
      return v;
   else if (vlog_kind(ctrl) == V_DELAY_CONTROL) {
      vlog_set_delay(v, ctrl);
      return v;
   }

   vlog_visit_only(ctrl, automatic_event_cb, NULL, V_REF);

   vlog_node_t b = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(b, CURRENT_LOC);
   vlog_set_value(v, save_right_side(b, lhs, vlog_value(v)));
   save_indexes(b, lhs);
   fork_after_event(b, ctrl, v);
   return b;
}

static vlog_node_t array_element_index(vlog_node_t array, int nth)
{
   // Index of the element in a position counted from the left:
   //    $left(array) - nth * $increment(array)

   vlog_node_t query[2];
   for (int i = 0; i < 2; i++) {
      query[i] = vlog_new(V_SYS_FCALL);
      vlog_set_ident(query[i], well_known(i ? W_DLR_INCREMENT : W_DLR_LEFT));
      vlog_set_subkind(query[i], i ? V_SYSTF_INCREMENT : V_SYSTF_LEFT);
      vlog_add_param(query[i], array);
      vlog_set_loc(query[i], vlog_loc(array));
   }

   vlog_node_t pos = vlog_new(V_NUMBER);
   vlog_set_number(pos, number_from_int(nth));
   vlog_set_loc(pos, vlog_loc(array));

   vlog_node_t off = vlog_new(V_BINARY);
   vlog_set_subkind(off, V_BINARY_TIMES);
   vlog_set_left(off, pos);
   vlog_set_right(off, query[1]);
   vlog_set_loc(off, vlog_loc(array));

   vlog_node_t index = vlog_new(V_BINARY);
   vlog_set_subkind(index, V_BINARY_MINUS);
   vlog_set_left(index, query[0]);
   vlog_set_right(index, off);
   vlog_set_loc(index, vlog_loc(array));

   return index;
}

static vlog_node_t pattern_element(vlog_node_t value, int nth, int count)
{
   // Select one element of the value assigned to a pattern

   vlog_node_t type = NULL, d = NULL;
   switch (vlog_kind(value)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
      if (vlog_has_ref(value)) {
         d = vlog_ref(value);
         type = vlog_get_type(value);
      }
      break;
   default:
      break;
   }

   if (type == NULL)
      ;
   else if (vlog_ranges(d) > 0) {
      vlog_node_t dim = vlog_range(d, 0);

      int64_t left, right;
      if (vlog_subkind(dim) == V_DIM_UNPACKED
          && vlog_get_const(vlog_left(dim), &left)
          && vlog_get_const(vlog_right(dim), &right)
          && llabs(left - right) + 1 != count) {
         if (nth == 0)
            parse_error(CURRENT_LOC, "assignment pattern has %d elements but "
                        "the value has %"PRIi64, count,
                        (int64_t)llabs(left - right) + 1);
         return NULL;
      }

      vlog_node_t v = vlog_new(V_BIT_SELECT);
      vlog_set_value(v, value);
      vlog_add_param(v, array_element_index(value, nth));
      vlog_set_loc(v, vlog_loc(value));
      return v;
   }
   else if (vlog_kind(type) == V_STRUCT_DECL) {
      const int nmembers = vlog_decls(type);
      if (nmembers != count) {
         if (nth == 0)
            parse_error(CURRENT_LOC, "assignment pattern has %d elements but "
                        "the value has %d", count, nmembers);
         return NULL;
      }

      vlog_node_t m = vlog_decl(type, nth);

      vlog_node_t v = vlog_new(V_MEMBER_REF);
      vlog_set_ident(v, vlog_ident(m));
      vlog_set_value(v, value);
      vlog_set_ref(v, m);
      vlog_set_loc(v, vlog_loc(value));
      return v;
   }

   if (nth == 0)
      parse_error(CURRENT_LOC, "sorry, this kind of value cannot be assigned "
                  "to an assignment pattern");

   return NULL;
}

static vlog_node_t p_pattern_assignment(void)
{
   // '{ variable_lvalue { , variable_lvalue } } = expression
   //    | '{ variable_lvalue { , variable_lvalue } } <= expression

   BEGIN("assignment to a pattern");

   vlog_node_t b = vlog_new(V_SEQ_BLOCK);

   consume(tTICK);
   consume(tLBRACE);

   SCOPED_A(vlog_node_t) targets = AINIT;
   do {
      vlog_node_t lhs = p_variable_lvalue();
      APUSH(targets, lhs);
   } while (optional(tCOMMA));

   consume(tRBRACE);

   const bool blocking = one_of(tEQ, tLE) != tLE;

   SCOPED_A(vlog_node_t) values = AINIT;
   if (peek() == tTICK && peek_nth(2) == tLBRACE) {
      consume(tTICK);
      consume(tLBRACE);

      do {
         vlog_node_t lhs = NULL;
         if (values.count < targets.count)
            lhs = targets.items[values.count];

         vlog_node_t value = p_pattern_or_expression(lhs);
         if (blocking && lhs != NULL)
            value = save_right_side(b, lhs, value);

         APUSH(values, value);
      } while (optional(tCOMMA));

      consume(tRBRACE);

      if (values.count != targets.count) {
         parse_error(CURRENT_LOC, "assignment pattern has %d elements but the "
                     "value has %d", targets.count, values.count);
         ATRIM(values, 0);
      }
   }
   else {
      vlog_node_t value = p_expression();

      // The targets may be elements of the value
      if (blocking && vlog_kind(value) != V_BIT_SELECT
          && (!vlog_has_ref(value) || vlog_get_type(value) != NULL))
         value = save_right_side(b, value, value);

      for (int i = 0; i < targets.count; i++) {
         vlog_node_t elem = pattern_element(value, i, targets.count);
         if (elem == NULL)
            break;

         APUSH(values, elem);
      }
   }

   for (int i = 0; i < values.count; i++) {
      if (!blocking)
         mark_nonblocking_target(targets.items[i]);

      vlog_node_t v = vlog_new(blocking ? V_BASSIGN : V_NBASSIGN);
      vlog_set_target(v, targets.items[i]);
      vlog_set_value(v, values.items[i]);
      vlog_set_loc(v, CURRENT_LOC);

      vlog_add_stmt(b, v);
   }

   consume(tSEMI);

   vlog_set_loc(b, CURRENT_LOC);
   return b;
}

static vlog_node_t p_procedural_timing_control(void)
{
   // delay_control | event_control | cycle_delay

   BEGIN("procedural timing control");

   switch (peek()) {
   case tAT:
      return p_event_control();
   case tHASH:
      return p_delay_control();
   default:
      should_not_reach_here();
   }
}

static vlog_node_t p_procedural_timing_control_statement(void)
{
   // procedural_timing_control statement_or_null

   BEGIN("procedural timing control statement");

   vlog_node_t v = vlog_new(V_TIMING);
   vlog_set_value(v, p_procedural_timing_control());

   vlog_node_t s = p_statement_or_null();
   if (s != NULL)
      vlog_add_stmt(v, s);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_seq_block(ident_t id)
{
   // begin [ : block_identifier ] { block_item_declaration }
   //   { statement_or_null } end [ : block_identifier ]

   BEGIN("sequential block");

   consume(tBEGIN);

   vlog_node_t v = vlog_new(V_SEQ_BLOCK);
   vlog_set_ident(v, id);
   vlog_set_loc(v, CURRENT_LOC);

   vlog_symtab_push(symtab, v);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (vlog_has_ident(v))
         parse_error(&state.last_loc, "cannot specify both a statement label "
                     "and a block name");
      else
         vlog_set_ident(v, name);
   }

   skip_over_attributes();

   if (vlog_has_ident(v))
      vlog_symtab_put(symtab, v);

   while (scan_block_item_declaration()) {
      p_block_item_declaration(v);
      skip_over_attributes();
   }

   while (not_at_token(tEND)) {
      vlog_node_t s = p_statement_or_null();
      if (s != NULL)
         vlog_add_stmt(v, s);
   }

   vlog_symtab_pop(symtab);

   if (vlog_has_ident(v))
      vlog_symtab_put_block(symtab, v, v);

   consume(tEND);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (!vlog_has_ident(v))
         parse_error(&state.last_loc, "initial block does not have a label");
      else if (name != vlog_ident(v))
         parse_error(&state.last_loc, "'%s' does not match label '%s'",
                     istr(name), istr(vlog_ident(v)));
   }

   return v;
}

static vlog_node_t p_par_block(ident_t id)
{
   // fork [ : block_identifier ] { block_item_declaration }
   //   { statement_or_null } join_keyword [ : block_identifier ]

   BEGIN("parallel block");

   consume(tFORK);

   vlog_node_t v = vlog_new(V_FORK);
   vlog_set_ident(v, id);
   vlog_set_loc(v, CURRENT_LOC);

   vlog_symtab_push(symtab, v);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (vlog_has_ident(v))
         parse_error(&state.last_loc, "cannot specify both a statement label "
                     "and a block name");
      else
         vlog_set_ident(v, name);
   }

   skip_over_attributes();

   if (vlog_has_ident(v))
      vlog_symtab_put(symtab, v);

   while (scan_block_item_declaration()) {
      p_block_item_declaration(v);
      skip_over_attributes();
   }

   // Cannot leave an enclosing loop or subroutine
   const unsigned save_depth = loop_depth;
   loop_depth = 0;
   fork_depth++;

   while (not_at_token(tJOIN) && peek() != tJOINANY && peek() != tJOINNONE) {
      vlog_node_t s = p_statement_or_null();
      if (s == NULL) {
         // This process finishes as soon as it starts
         s = vlog_new(V_SEQ_BLOCK);
         vlog_set_loc(s, &state.last_loc);
      }

      vlog_add_stmt(v, s);
   }

   loop_depth = save_depth;
   fork_depth--;

   vlog_symtab_pop(symtab);

   if (vlog_has_ident(v))
      vlog_symtab_put_block(symtab, v, v);

   switch (one_of(tJOIN, tJOINANY, tJOINNONE)) {
   case tJOINANY:
      vlog_set_subkind(v, V_JOIN_ANY);
      break;
   case tJOINNONE:
      vlog_set_subkind(v, V_JOIN_NONE);
      break;
   default:
      vlog_set_subkind(v, V_JOIN_ALL);
      break;
   }

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (!vlog_has_ident(v))
         parse_error(&state.last_loc, "fork block does not have a label");
      else if (name != vlog_ident(v))
         parse_error(&state.last_loc, "'%s' does not match label '%s'",
                     istr(name), istr(vlog_ident(v)));
   }

   return v;
}

static vlog_node_t p_method_call_statement(vlog_node_t call);

static vlog_node_t p_subroutine_call_statement(void)
{
   // subroutine_call ; | void ' ( function_subroutine_call ) ;

   BEGIN("subroutine call statement");

   vlog_node_t v;
   switch (peek()) {
   case tSYSTASK:
      v = p_subroutine_call(V_SYS_TCALL);
      break;
   case tVOID:
      {
         consume(tVOID);
         consume(tTICK);
         consume(tLPAREN);

         const vlog_kind_t kind =
            peek() == tSYSTASK ? V_SYS_FCALL : V_USER_FCALL;

         vlog_node_t call;
         if (scan(tID, tTHIS, tSUPER))
            call = p_primary();   // May be a method of an object
         else
            call = p_subroutine_call(kind);

         switch (vlog_kind(call)) {
         case V_USER_FCALL:
         case V_SYS_FCALL:
         case V_METHOD_CALL:
         case V_ARRAY_METHOD:
            break;
         default:
            parse_error(vlog_loc(call), "only a function call can be cast to "
                        "void");
            break;
         }

         v = vlog_new(V_VOID_CALL);
         vlog_set_value(v, call);

         consume(tRPAREN);
      }
      break;
   case tID:
      if (scan_process_scope()) {
         v = p_method_call_statement(p_member_select(p_process_member()));
         break;
      }
      // Fall-through
   default:
      v = p_subroutine_call(V_USER_TCALL);
      if (peek() == tDOT && vlog_kind(v) == V_USER_TCALL
          && vlog_has_ref(v)) {
         // Method of the object returned by a function
         vlog_change_kind(v, V_USER_FCALL);
         v = p_index_select(p_member_select(v));
         if (vlog_kind(v) == V_USER_FCALL)
            vlog_change_kind(v, V_USER_TCALL);
         else if (vlog_kind(v) == V_SYS_FCALL)
            v = randomize_statement(v);
         else if (vlog_kind(v) == V_ARRAY_METHOD
                  || vlog_kind(v) == V_METHOD_CALL)
            v = p_method_call_statement(v);
      }
      break;
   }

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_assert_kind_t p_unique_priority(void)
{
   // unique | unique0 | priority

   BEGIN("unique priority");

   switch (one_of(tUNIQUE, tUNIQUE0, tPRIORITY)) {
   case tUNIQUE: return V_ASSERT_UNIQUE;
   case tUNIQUE0: return V_ASSERT_UNIQUE0;
   default: return V_ASSERT_PRIORITY;
   }
}

static void add_unique_check(vlog_node_t v, vlog_node_t last,
                             vlog_assert_kind_t kind, const char *name)
{
   // The violation report of a statement declared unique, unique0 or
   // priority is a special assertion at the end of the else branch or
   // default item, which is created if there is none.  See 1800-2023
   // sections 12.4.2 and 12.5.3.

   const bool is_if = vlog_kind(v) == V_IF;

   if (last == NULL) {
      last = vlog_new(is_if ? V_COND : V_CASE_ITEM);
      vlog_set_loc(last, CURRENT_LOC);

      if (is_if)
         vlog_add_cond(v, last);
      else
         vlog_add_stmt(v, last);
   }
   else if (kind == V_ASSERT_PRIORITY)
      return;   // Always has a match
   else
      kind = V_ASSERT_UNIQUE0;

   vlog_node_t zero = vlog_new(V_NUMBER);
   vlog_set_loc(zero, CURRENT_LOC);
   vlog_set_number(zero, number_from_int(0));

   vlog_node_t check = vlog_new(V_ASSERT);
   vlog_set_loc(check, CURRENT_LOC);
   vlog_set_subkind(check, kind);
   vlog_set_ident(check, ident_new(name));
   vlog_set_value(check, zero);

   vlog_add_stmt(last, check);
}

static vlog_node_t p_conditional_statement(void)
{
   // [ unique_priority ] if ( cond_predicate ) statement_or_null
   //     { else if ( cond_predicate ) statement_or_null }
   //     [ else statement_or_null ]

   BEGIN("conditional statement");

   vlog_node_t v = vlog_new(V_IF);

   vlog_assert_kind_t check = V_ASSERT_IMMEDIATE;
   if (scan(tUNIQUE, tUNIQUE0, tPRIORITY))
      check = p_unique_priority();

   consume(tIF);
   consume(tLPAREN);

   vlog_node_t c0 = vlog_new(V_COND);
   vlog_set_value(c0, p_cond_predicate());
   vlog_add_cond(v, c0);

   consume(tRPAREN);

   vlog_node_t s0 = p_statement_or_null();
   if (s0 != NULL)
      vlog_add_stmt(c0, s0);

   bool stop = false;
   while (!stop && optional(tELSE)) {
      vlog_node_t c = vlog_new(V_COND);
      vlog_add_cond(v, c);

      if (optional(tIF)) {
         consume(tLPAREN);
         vlog_set_value(c, p_cond_predicate());
         consume(tRPAREN);
      }
      else
         stop = true;

      vlog_node_t s = p_statement_or_null();
      if (s != NULL)
         vlog_add_stmt(c, s);
   }

   if (check != V_ASSERT_IMMEDIATE) {
      const int last = vlog_conds(v) - 1;
      add_unique_check(v, stop ? vlog_cond(v, last) : NULL, check, "if");
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_variable_assignment(vlog_kind_t kind)
{
   // variable_lvalue = expression

   BEGIN("variable assignment");

   vlog_node_t lhs = p_variable_lvalue();

   vlog_node_t v = vlog_new(kind);
   vlog_set_target(v, lhs);

   consume(tEQ);

   vlog_set_value(v, p_pattern_or_expression(lhs));

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_list_of_variable_assignments(vlog_node_t parent)
{
   // variable_assignment { , variable_assignment }

   BEGIN("list of variable assignments");

   do {
      vlog_node_t v = p_variable_assignment(V_BASSIGN);
      vlog_add_stmt(parent, v);
   } while (optional(tCOMMA));
}

static bool declare_before_value(vlog_node_t v)
{
   // The initial value can use the variable itself, for example to call a
   // method which depends only on its type.  The name keeps the meaning it
   // already has if it is declared in an outer scope.

   if (vlog_symtab_query(symtab, vlog_ident(v)) != NULL)
      return false;

   vlog_set_loc(v, &state.last_loc);
   vlog_symtab_put(symtab, v);
   return true;
}

static void p_for_variable_declaration(vlog_node_t parent)
{
   // [ var ] data_type variable_identifier = expression
   //   { , variable_identifier = expression }

   BEGIN("for variable declaration");

   optional(tVAR);

   vlog_node_t dt = p_data_type();

   do {
      vlog_node_t v = vlog_new(V_LOCAL_DECL);
      vlog_set_ident(v, p_identifier());
      vlog_set_type(v, dt);
      vlog_set_flags(v, VLOG_F_AUTOMATIC);

      const bool declared = declare_before_value(v);

      consume(tEQ);

      vlog_set_value(v, p_expression());

      vlog_set_loc(v, CURRENT_LOC);
      vlog_add_decl(parent, v);

      if (!declared)
         vlog_symtab_put(symtab, v);
   } while (peek_nth(2) == tID && peek_nth(3) == tEQ && optional(tCOMMA));
}

static vlog_node_t p_for_initialization(void)
{
   // list_of_variable_assignments
   //   | for_variable_declaration { , for_variable_declaration }

   BEGIN("for initialization");

   vlog_node_t v = vlog_new(V_FOR_INIT);

   if (scan_type_declaration() || peek() == tVAR) {
      do {
         p_for_variable_declaration(v);
      } while (optional(tCOMMA));
   }
   else
      p_list_of_variable_assignments(v);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_for_step_assignment(void)
{
   // operator_assignment | inc_or_dec_expression | function_subroutine_call

   BEGIN("for step assignment");

   switch (peek()) {
   case tPLUSPLUS:
   case tMINUSMINUS:
      return p_inc_or_dec_expression(NULL);
   default:
      {
         vlog_node_t head = p_variable_lvalue();

         switch (peek()) {
         case tPLUSPLUS:
         case tMINUSMINUS:
            return p_inc_or_dec_expression(head);
         default:
            return p_operator_assignment(head);
         }
      }
   }
}

static vlog_node_t p_for_step(void)
{
   // for_step_assignment { , for_step_assignment }

   BEGIN("for step");

   vlog_node_t v = vlog_new(V_FOR_STEP);

   do {
      vlog_add_stmt(v, p_for_step_assignment());
   } while (optional(tCOMMA));

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_loop_body(vlog_node_t loop)
{
   // statement_or_null

   EXTEND("loop body");

   loop_depth++;

   vlog_node_t s = p_statement_or_null();
   if (s != NULL)
      vlog_add_stmt(loop, s);

   loop_depth--;
}

static void p_loop_variables(vlog_node_t loop)
{
   // [ index_variable_identifier ] { , [ index_variable_identifier ] }

   BEGIN("loop variables");

   const vlog_shape_t shape = vlog_shape_of(vlog_value(loop));

   // Dimensions without a variable are not iterated over and may be left
   // out at the end
   int skipped = 0;
   do {
      if (peek() == tID) {
         for (; skipped > 0; skipped--) {
            vlog_node_t e = vlog_new(V_EMPTY);
            vlog_set_loc(e, &state.last_loc);
            vlog_add_decl(loop, e);
         }

         vlog_node_t dim = vlog_shape_dim(shape, vlog_decls(loop));
         const bool is_assoc =
            dim != NULL && vlog_is_assoc_dim(dim) && vlog_has_type(dim);

         vlog_node_t v = vlog_new(V_LOCAL_DECL);
         vlog_set_ident(v, p_identifier());
         vlog_set_type(v, is_assoc ? vlog_type(dim) : int_type());
         vlog_set_flags(v, VLOG_F_AUTOMATIC | VLOG_F_CONST);
         vlog_set_loc(v, &state.last_loc);

         vlog_symtab_put(symtab, v);
         vlog_add_decl(loop, v);
      }
      else
         skipped++;
   } while (optional(tCOMMA));

   if (vlog_decls(loop) == 0)
      parse_error(&state.last_loc, "a foreach loop must have at least one "
                  "loop variable");
}

static vlog_node_t p_foreach_prefix(vlog_node_t prefix)
{
   // The indexes before the last pair of brackets select an element which
   // is another array as in "foreach (a[0].b[i])"

   while (peek() == tLSQUARE && vlog_shape_unpacked(vlog_shape_of(prefix)) > 0) {
      int next = 2, depth = 1;
      for (; next < TOKENQ_SIZE - 1 && depth > 0; next++) {
         const token_t tok = peek_nth(next);
         if (tok == tLSQUARE)
            depth++;
         else if (tok == tRSQUARE)
            depth--;
         else if (tok == tSEMI || tok == tEOF)
            return prefix;
      }

      if (peek_nth(next) != tLSQUARE && peek_nth(next) != tDOT)
         break;

      consume(tLSQUARE);

      vlog_node_t expr = p_expression();

      if (vlog_kind(prefix) == V_BIT_SELECT)
         vlog_add_param(prefix, expr);
      else {
         vlog_node_t bs = vlog_new(V_BIT_SELECT);
         vlog_set_loc(bs, CURRENT_LOC);
         vlog_set_value(bs, prefix);
         vlog_add_param(bs, expr);

         prefix = bs;
      }

      consume(tRSQUARE);

      prefix = p_member_select(prefix);
   }

   return prefix;
}

static vlog_node_t p_loop_statement(void)
{
   // forever statement_or_null
   //   | repeat ( expression ) statement_or_null
   //   | while ( expression ) statement_or_null
   //   | for ( [ for_initialization ] ; [ expression ] ; [ for_step ] )
   //       statement_or_null
   //   | do statement_or_null while ( expression ) ;
   //   | foreach ( ps_or_hierarchical_array_identifier [ loop_variables ] )
   //       statement

   BEGIN("loop statement");

   switch (one_of(tFOREVER, tWHILE, tREPEAT, tDO, tFOR, tFOREACH)) {
   case tFOREVER:
      {
         vlog_node_t v = vlog_new(V_FOREVER);

         p_loop_body(v);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }

   case tWHILE:
      {
         vlog_node_t v = vlog_new(V_WHILE);

         consume(tLPAREN);
         vlog_set_value(v, p_expression());
         consume(tRPAREN);

         p_loop_body(v);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }

   case tREPEAT:
      {
         vlog_node_t v = vlog_new(V_REPEAT);

         consume(tLPAREN);
         vlog_set_value(v, p_expression());
         consume(tRPAREN);

         p_loop_body(v);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }

   case tDO:
      {
         vlog_node_t v = vlog_new(V_DO_WHILE);

         p_loop_body(v);

         consume(tWHILE);

         consume(tLPAREN);
         vlog_set_value(v, p_expression());
         consume(tRPAREN);
         consume(tSEMI);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }

   case tFOR:
      {
         vlog_node_t v = vlog_new(V_FOR_LOOP);

         vlog_symtab_push(symtab, v);

         consume(tLPAREN);

         if (not_at_token(tSEMI))
            vlog_set_left(v, p_for_initialization());
         else
            vlog_set_left(v, vlog_new(V_FOR_INIT));

         consume(tSEMI);

         if (not_at_token(tSEMI))
            vlog_set_value(v, p_expression());

         consume(tSEMI);

         if (not_at_token(tRPAREN))
            vlog_set_right(v, p_for_step());
         else
            vlog_set_right(v, vlog_new(V_FOR_STEP));

         consume(tRPAREN);

         p_loop_body(v);

         vlog_symtab_pop(symtab);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }

   case tFOREACH:
      {
         vlog_node_t v = vlog_new(V_FOREACH);

         consume(tLPAREN);

         if (peek() == tID && is_instance(peek_reference()))
            vlog_set_value(v, p_hierarchical_identifier(p_identifier()));
         else {
            vlog_node_t ref;
            if (scan(tTHIS, tSUPER))
               ref = p_implicit_class_handle();
            else if (peek_scope() != 0) {
               vlog_node_t d = p_package_scoped_identifier();

               ref = vlog_new(V_REF);
               vlog_set_ident(ref, d != NULL ? vlog_ident(d) : error_marker());
               vlog_set_loc(ref, &state.last_loc);

               if (d != NULL)
                  vlog_set_ref(ref, d);
               else
                  vlog_symtab_lookup(symtab, ref);
            }
            else
               ref = make_reference(p_identifier());

            vlog_set_value(v, p_foreach_prefix(p_member_select(ref)));
         }

         vlog_symtab_push(symtab, v);

         consume(tLSQUARE);
         p_loop_variables(v);
         consume(tRSQUARE);

         consume(tRPAREN);

         p_loop_body(v);

         vlog_symtab_pop(symtab);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }

   default:
      should_not_reach_here();
   }
}

static vlog_node_t p_wait_statement(void)
{
   // wait ( expression ) statement_or_null
   //   | wait fork ;
   //   | wait_order ( hierarchical_identifier { , hierarchical_identifier } )
   //       action_block

   BEGIN("wait statement");

   consume(tWAIT);

   vlog_node_t v = vlog_new(V_WAIT);

   if (optional(tFORK)) {
      // Has no value
      consume(tSEMI);

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   consume(tLPAREN);

   vlog_set_value(v, p_expression());

   consume(tRPAREN);

   vlog_node_t s = p_statement_or_null();
   if (s != NULL)
      vlog_add_stmt(v, s);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_case_item(vlog_case_kind_t kind, vlog_node_t type)
{
   // case_item_expression { , case_item_expression } : statement_or_null
   //   | range_list : statement_or_null
   //   | default [ : ] statement_or_null

   BEGIN("case item");

   vlog_node_t v = vlog_new(V_CASE_ITEM);

   if (optional(tDEFAULT))
      optional(tCOLON);
   else {
      do {
         if (kind == V_CASE_INSIDE)
            vlog_add_param(v, p_value_range());
         else if (type != NULL)
            vlog_add_param(v, make_type_match(type, p_type_reference(),
                                               false));
         else
            vlog_add_param(v, p_expression());
      } while (optional(tCOMMA));

      consume(tCOLON);
   }

   vlog_set_loc(v, CURRENT_LOC);

   vlog_node_t s = p_statement_or_null();
   if (s != NULL)
      vlog_add_stmt(v, s);

   return v;
}

static vlog_node_t p_case_statement(void)
{
   // [ unique_priority ] case_keyword ( case_expression )
   //        case_item { case_item } endcase
   //   | [ unique_priority ] case_keyword ( case_expression ) matches
   //        case_pattern_item { case_pattern_item } endcase
   //   | [ unique_priority ] case ( case_expression ) inside case_inside_item
   //        { case_inside_item } endcase

   BEGIN("case statement");

   vlog_assert_kind_t check = V_ASSERT_IMMEDIATE;
   if (scan(tUNIQUE, tUNIQUE0, tPRIORITY))
      check = p_unique_priority();

   vlog_case_kind_t kind = V_CASE_NORMAL;
   switch (one_of(tCASE, tCASEX, tCASEZ)) {
   case tCASEX: kind = V_CASE_X; break;
   case tCASEZ: kind = V_CASE_Z; break;
   }

   vlog_node_t v = vlog_new(V_CASE);
   vlog_set_subkind(v, kind);

   consume(tLPAREN);

   vlog_node_t type = NULL;
   if (peek() == tTYPE && peek_after_type_reference() == tRPAREN) {
      // Find the first item with the same type
      type = p_type_reference();

      vlog_node_t one = vlog_new(V_NUMBER);
      vlog_set_number(one, number_from_int(1));
      vlog_set_loc(one, &state.last_loc);
      vlog_set_value(v, one);
   }
   else
      vlog_set_value(v, p_expression());

   consume(tRPAREN);

   if (peek() == tINSIDE) {
      consume(tINSIDE);

      if (kind != V_CASE_NORMAL)
         parse_error(&state.last_loc, "inside can only be used with the case "
                     "keyword");

      vlog_set_subkind(v, (kind = V_CASE_INSIDE));
   }

   vlog_node_t default_item = NULL;
   do {
      vlog_node_t item = p_case_item(kind, type);
      vlog_add_stmt(v, item);

      if (vlog_params(item) == 0)
         default_item = item;
   } while (not_at_token(tENDCASE));

   consume(tENDCASE);

   if (check != V_ASSERT_IMMEDIATE)
      add_unique_check(v, default_item, check, "case");

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_randcase_statement(void)
{
   // randcase randcase_item { randcase_item } endcase

   // The branch is chosen by a function which is passed all the weights

   BEGIN("randcase statement");

   consume(tID);

   vlog_node_t v = vlog_new(V_CASE);
   vlog_set_subkind(v, V_CASE_NORMAL);

   vlog_node_t call = vlog_new(V_SYS_FCALL);
   vlog_set_ident(call, ident_new("$nvc_randcase"));
   vlog_set_subkind(call, V_SYSTF_NONE);

   int nth = 0;
   do {
      vlog_node_t item = vlog_new(V_CASE_ITEM);

      vlog_node_t k = vlog_new(V_NUMBER);
      vlog_set_number(k, number_from_int(nth++));
      vlog_set_loc(k, &state.last_loc);
      vlog_add_param(item, k);

      vlog_add_param(call, p_expression());

      consume(tCOLON);

      vlog_set_loc(item, &state.last_loc);

      vlog_node_t s = p_statement_or_null();
      if (s != NULL)
         vlog_add_stmt(item, s);

      vlog_add_stmt(v, item);
   } while (not_at_token(tENDCASE));

   consume(tENDCASE);

   vlog_set_loc(call, CURRENT_LOC);
   vlog_set_value(v, call);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_event_trigger(void)
{
   // -> hierarchical_event_identifier ;
   //   | ->> [ delay_or_event_control ] hierarchical_event_identifier ;

   BEGIN("event trigger");

   vlog_node_t v = vlog_new(V_EVENT_TRIGGER), ctrl = NULL;

   if (one_of(tIFIMPL, tNBTRIGGER) == tNBTRIGGER) {
      vlog_set_subkind(v, V_TRIGGER_NONBLOCKING);

      if (peek() == tHASH)
         vlog_set_delay(v, p_delay_or_event_control());
      else if (scan(tAT, tREPEAT))
         ctrl = p_delay_or_event_control();
   }
   else
      vlog_set_subkind(v, V_TRIGGER_BLOCKING);

   if (peek_scope())
      vlog_set_target(v, p_package_scoped_select());
   else if (scan(tTHIS, tSUPER))
      vlog_set_target(v, p_variable_lvalue());
   else
      vlog_set_target(v, p_select(p_identifier()));

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);

   if (ctrl == NULL)
      return v;

   vlog_node_t b = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(b, CURRENT_LOC);
   save_indexes(b, vlog_target(v));
   fork_after_event(b, ctrl, v);
   return b;
}

static vlog_node_t p_procedural_continuous_assignment(void)
{
   // assign variable_assignment | deassign variable_lvalue
   //   | force variable_assignment | force net_assignment
   //   | release variable_lvalue | release net_lvalue

   BEGIN("procedural continuous assignment");

   switch (one_of(tASSIGN, tDEASSIGN, tFORCE, tRELEASE)) {
   case tASSIGN:
   default:
      {
         // See 1800-2023 section 10.6.1
         vlog_node_t v = p_variable_assignment(V_ASSIGN);
         const vlog_kind_t kind = vlog_kind(vlog_target(v));
         if (kind == V_BIT_SELECT || kind == V_PART_SELECT)
            rule_at(vlog_loc(vlog_target(v)), "the target of a procedural "
                    "continuous assignment should be a whole variable");
         return v;
      }
   case tDEASSIGN:
      {
         vlog_node_t v = vlog_new(V_DEASSIGN);
         vlog_set_target(v, p_variable_lvalue());
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   case tFORCE:
      return p_variable_assignment(V_FORCE);
   case tRELEASE:
      {
         vlog_node_t v = vlog_new(V_RELEASE);
         vlog_set_target(v, p_variable_lvalue());
         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   }
}

static vlog_node_t p_disable_statement(void)
{
   // disable hierarchical_task_identifier ;
   //   | disable hierarchical_block_identifier ;
   //   | disable fork ;

   BEGIN("disable statement");

   consume(tDISABLE);

   if (optional(tFORK)) {
      // Has no name
      consume(tSEMI);

      vlog_node_t v = vlog_new(V_DISABLE);
      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   ident_t name = p_identifier();
   while (optional(tDOT))
      name = ident_prefix(name, p_identifier(), '.');

   vlog_node_t v = vlog_new(V_DISABLE);
   vlog_set_ident(v, name);
   vlog_set_loc(v, &state.last_loc);

   vlog_symtab_lookup(symtab, v);

   consume(tSEMI);
   return v;
}

static vlog_node_t p_jump_statement(void)
{
   // return [ expression ] ; | break ; | continue ;

   BEGIN("jump statement");

   const token_t token = one_of(tRETURN, tBREAK, tCONTINUE);

   switch (token) {
   case tBREAK:
   case tCONTINUE:
      {
         const bool is_break = token == tBREAK;

         if (loop_depth == 0)
            parse_error(&state.last_loc, "%s statement can only be used in "
                        "a loop", is_break ? "break" : "continue");

         vlog_node_t v = vlog_new(is_break ? V_BREAK : V_CONTINUE);

         consume(tSEMI);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   case tRETURN:
      {
         vlog_node_t v = vlog_new(V_RETURN);

         vlog_node_t subr = vlog_symtab_subr(symtab);
         if (subr == NULL)
            parse_error(&state.last_loc, "return statement can only be used "
                        "in a subroutine");
         else if (fork_depth > 0)
            parse_error(&state.last_loc, "return statement cannot be used "
                        "inside a fork");
         else
            vlog_set_ref(v, subr);

         if (peek() != tSEMI) {
            if (subr != NULL && is_constructor(subr))
               parse_error(&state.last_loc, "return statement in a constructor "
                           "cannot have an expression");

            vlog_node_t dt = NULL;
            if (subr != NULL && vlog_kind(subr) == V_FUNC_DECL
                && vlog_has_type(subr))
               dt = vlog_type(subr);

            vlog_set_value(v, p_pattern_or_expression(dt));
         }
         else if (subr != NULL && is_constructor(subr))
            vlog_set_value(v, this_reference("this"));

         consume(tSEMI);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
   default:
      should_not_reach_here();
   }
}

static vlog_node_t p_immediate_assertion_statement(void)
{
   // simple_immediate_assertion_statement
   //    | deferred_immediate_assertion_statement
   //
   // simple_immediate_assertion_statement ::=
   //      assert ( expression ) action_block
   //    | assume ( expression ) action_block
   //    | cover ( expression ) statement_or_null
   //
   // The deferred statements have #0 or final after the first keyword

   BEGIN("immediate assertion statement");

   vlog_node_t v = vlog_new(V_ASSERT);
   vlog_set_subkind(v, V_ASSERT_IMMEDIATE);

   const token_t kind = one_of(tASSERT, tASSUME, tCOVER);

   if (optional(tHASH)) {
      vlog_set_subkind(v, V_ASSERT_OBSERVED);

      int64_t delay;
      if (!vlog_get_const(p_unsigned_number(), &delay) || delay != 0)
         parse_error(&state.last_loc, "the delay of a deferred assertion "
                     "must be zero");
   }
   else if (optional(tFINAL))
      vlog_set_subkind(v, V_ASSERT_FINAL);

   consume(tLPAREN);

   vlog_set_value(v, p_expression());

   consume(tRPAREN);

   if (kind == tCOVER) {
      vlog_node_t c0 = vlog_new(V_COND), c1 = vlog_new(V_COND);
      vlog_node_t s = p_statement_or_null();
      if (s != NULL)
         vlog_add_stmt(c0, s);

      vlog_add_cond(v, c0);
      vlog_add_cond(v, c1);   // Not an error if the expression is false
   }
   else
      p_action_block(v);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

////////////////////////////////////////////////////////////////////////////////
// Concurrent assertions
//
// These are parsed but not checked during simulation, see 1800-2023 section
// 16.  The parser only finds the end of the construct: there are no nodes for
// properties and sequences and the names are not looked up.  Words which can
// only follow or precede an operand here are not keywords in the scanner as
// they are common names in other code.

static void p_property_expr(void);
static void p_skipped_statement(void);

static bool scan_word(int nth, const char *const *words)
{
   if (peek_nth(nth) != tID)
      return false;

   ident_t id = peek_ident(nth);
   for (; *words != NULL; words++) {
      if (icmp(id, *words))
         return true;
   }

   return false;
}

static bool scan_property_prefix(int nth)
{
   static const char *const words[] = {
      "nexttime", "s_nexttime", "s_always", "eventually", "s_eventually", NULL
   };

   return scan_word(nth, words);
}

static bool scan_property_abort(int nth)
{
   static const char *const words[] = {
      "accept_on", "reject_on", "sync_accept_on", "sync_reject_on", NULL
   };

   return scan_word(nth, words);
}

static bool scan_property_infix(int nth)
{
   static const char *const words[] = {
      "throughout", "within", "intersect", "until", "s_until", "until_with",
      "s_until_with", "implies", NULL
   };

   return scan_word(nth, words);
}

static bool scan_dist(int nth)
{
   static const char *const words[] = { "dist", NULL };
   return scan_word(nth, words) && peek_nth(nth + 1) == tLBRACE;
}

static bool scan_type_keyword(void)
{
   return scan(tREG, tLOGIC, tBIT, tBYTE, tSHORTINT, tSVINT, tLONGINT,
               tINTEGER, tTIME, tSVREAL, tSHORTREAL, tREALTIME, tSTRINGK,
               tEVENT, tCHANDLE, tVOID, tSIGNED, tUNSIGNED);
}

static void skip_token(void)
{
   const token_t tok = peek();
   consume(tok);

   if (tok == tNUMBER)
      free(state.last_lval.str);
   else
      free_token(tok, &state.last_lval);
}

static void p_const_or_range_expression(void)
{
   // constant_expression | constant_expression : constant_expression
   //   | constant_expression : $

   BEGIN("range expression");

   p_property_expr();

   if (optional(tCOLON))
      p_property_expr();
}

static void p_cycle_delay_range(void)
{
   // ## constant_primary
   //   | ## [ cycle_delay_const_range_expression ]
   //   | ##[*]
   //   | ##[+]

   BEGIN("cycle delay range");

   consume(tCYCLEDLY);

   switch (peek()) {
   case tLSQUARE:
      consume(tLSQUARE);
      if (scan(tTIMES, tPLUS) && peek_nth(2) == tRSQUARE)
         consume(peek());
      else
         p_const_or_range_expression();
      consume(tRSQUARE);
      break;
   case tLPAREN:
      consume(tLPAREN);
      p_property_expr();
      consume(tRPAREN);
      break;
   case tUNSNUM:
   case tNUMBER:
      skip_token();
      break;
   case tID:
      p_identifier();
      while (optional(tSCOPE))
         p_identifier();
      break;
   default:
      one_of(tLSQUARE, tLPAREN, tUNSNUM, tNUMBER, tID);
      break;
   }
}

static bool scan_boolean_abbrev(void)
{
   if (peek() != tLSQUARE)
      return false;

   switch (peek_nth(2)) {
   case tTIMES:
   case tEQ:
   case tIFIMPL:
      return true;
   case tPLUS:
      return peek_nth(3) == tRSQUARE;
   default:
      return false;
   }
}

static void p_boolean_abbrev(void)
{
   // consecutive_repetition | nonconsecutive_repetition | goto_repetition

   // consecutive_repetition ::= [* const_or_range_expression ] | [*] | [+]
   // nonconsecutive_repetition ::= [= const_or_range_expression ]
   // goto_repetition ::= [-> const_or_range_expression ]

   BEGIN("repetition");

   consume(tLSQUARE);

   switch (one_of(tTIMES, tPLUS, tEQ, tIFIMPL)) {
   case tTIMES:
      if (peek() != tRSQUARE)
         p_const_or_range_expression();
      break;
   case tEQ:
   case tIFIMPL:
      p_const_or_range_expression();
      break;
   }

   consume(tRSQUARE);
}

static void p_clocking_event(void)
{
   // @ ps_identifier | @ hierarchical_identifier | @ ( event_expression )

   BEGIN("clocking event");

   consume(tAT);

   switch (peek()) {
   case tLPAREN:
      consume(tLPAREN);
      do {
         p_property_expr();
      } while (optional(tCOMMA));
      consume(tRPAREN);
      break;
   case tSYSTASK:
      consume(tSYSTASK);   // Only $global_clock
      break;
   case tID:
      do {
         p_identifier();
      } while (optional(tSCOPE) || optional(tDOT));
      break;
   default:
      one_of(tID, tLPAREN, tSYSTASK);
      break;
   }
}

static void p_sequence_match_item(void)
{
   // operator_assignment | inc_or_dec_expression | subroutine_call

   // Also used for the actual arguments of an instance

   BEGIN("sequence match item");

   if (peek() == tAT) {
      p_clocking_event();
      if (scan(tCOMMA, tRPAREN))
         return;
   }

   p_property_expr();

   if (scan(tEQ, tPLUSEQ, tMINUSEQ, tTIMESEQ, tDIVEQ, tPERCENTEQ, tAMPEQ,
            tBAREQ, tCARETEQ, tLSLEQ, tLSREQ, tASLEQ, tASREQ)) {
      consume(peek());
      p_property_expr();
   }
}

static void p_property_list_of_arguments(void)
{
   // [ property_actual_arg ] { , [ property_actual_arg ] }
   //      { , . identifier ( [ property_actual_arg ] ) }
   //   | . identifier ( [ property_actual_arg ] )
   //      { , . identifier ( [ property_actual_arg ] ) }

   BEGIN("list of arguments");

   consume(tLPAREN);

   do {
      if (scan(tCOMMA, tRPAREN))
         continue;   // Empty argument
      else if (optional(tDOT)) {
         p_identifier();
         consume(tLPAREN);
         if (peek() != tRPAREN)
            p_sequence_match_item();
         consume(tRPAREN);
      }
      else
         p_sequence_match_item();
   } while (optional(tCOMMA));

   consume(tRPAREN);
}

static void p_distribution_list(void)
{
   // { dist_item { , dist_item } }

   // dist_item ::= value_range [ := expression | :/ expression ]
   //   | default :/ expression

   BEGIN("list of values");

   consume(tLBRACE);

   do {
      if (optional(tDEFAULT))
         ;
      else if (optional(tLSQUARE)) {
         p_const_or_range_expression();
         consume(tRSQUARE);
      }
      else
         p_property_expr();

      if (optional(tCOLON)) {
         one_of(tEQ, tOVER);
         p_property_expr();
      }
   } while (optional(tCOMMA));

   consume(tRBRACE);
}

static void p_property_concatenation(void)
{
   // concatenation | multiple_concatenation | streaming_concatenation
   //   | assignment_pattern | empty_unpacked_array_concatenation

   BEGIN("concatenation");

   consume(tLBRACE);

   if (scan(tSHIFTLL, tSHIFTRL)) {
      consume(peek());
      if (peek() != tLBRACE)
         p_property_expr();
      p_property_concatenation();
   }
   else if (peek() != tRBRACE) {
      do {
         if (!optional(tDEFAULT))
            p_property_expr();

         if (optional(tCOLON))
            p_property_expr();
         else if (peek() == tLBRACE)
            p_property_concatenation();
      } while (optional(tCOMMA));
   }

   consume(tRBRACE);
}

static void p_property_primary(void)
{
   // Any primary or sequence_instance or property_instance
   //   | ( property_expr { , sequence_match_item } )

   BEGIN("primary");

   bool callable = false;
   switch (peek()) {
   case tID:
      p_identifier();
      while (optional(tSCOPE))
         p_identifier();
      callable = true;
      break;
   case tSYSTASK:
      consume(tSYSTASK);
      callable = true;
      break;
   case tLPAREN:
      consume(tLPAREN);
      do {
         p_sequence_match_item();
      } while (optional(tCOMMA));
      consume(tRPAREN);
      break;
   case tLBRACE:
      p_property_concatenation();
      break;
   case tTICK:
      consume(tTICK);
      p_property_concatenation();
      break;
   case tNUMBER:
   case tUNSNUM:
   case tREAL:
   case tTIMELIT:
   case tSTRING:
   case tNULL:
   case tDOLLAR:
   case tTHIS:
   case tSUPER:
      skip_token();
      break;
   default:
      if (scan_type_keyword()) {
         do {
            consume(peek());
         } while (scan_type_keyword());
      }
      else {
         one_of(tID, tSYSTASK, tLPAREN, tLBRACE, tNUMBER, tUNSNUM, tREAL,
                tTIMELIT, tSTRING, tDOLLAR);
         return;
      }
      break;
   }

   for (;;) {
      switch (peek()) {
      case tDOT:
         consume(tDOT);
         // The names of some methods are keywords
         if (scan(tAND, tOR, tXOR, tUNIQUE))
            consume(peek());
         else
            p_identifier();
         callable = true;
         continue;
      case tLPAREN:
         if (!callable)
            return;
         p_property_list_of_arguments();
         callable = false;
         continue;
      case tLSQUARE:
         if (scan_boolean_abbrev())
            p_boolean_abbrev();
         else {
            consume(tLSQUARE);
            p_property_expr();
            if (scan(tCOLON, tINDEXPOS, tINDEXNEG)) {
               consume(peek());
               p_property_expr();
            }
            consume(tRSQUARE);
         }
         callable = false;
         continue;
      case tTICK:
         consume(tTICK);
         if (peek() == tLBRACE)
            p_property_concatenation();
         else {
            consume(tLPAREN);
            p_property_expr();
            consume(tRPAREN);
         }
         callable = false;
         continue;
      case tWITH:
         consume(tWITH);
         consume(tLPAREN);
         p_property_expr();
         consume(tRPAREN);
         callable = false;
         continue;
      case tPLUSPLUS:
      case tMINUSMINUS:
         consume(peek());
         callable = false;
         continue;
      default:
         return;
      }
   }
}

static void p_property_case(void)
{
   // case ( expression_or_dist ) property_case_item
   //   { property_case_item } endcase

   // property_case_item ::=
   //    expression_or_dist { , expression_or_dist } : property_expr ;
   //      | default [ : ] property_expr ;

   BEGIN("property case");

   consume(tCASE);
   consume(tLPAREN);
   p_property_expr();
   consume(tRPAREN);

   do {
      if (optional(tDEFAULT))
         optional(tCOLON);
      else {
         do {
            p_property_expr();
         } while (optional(tCOMMA));

         consume(tCOLON);
      }

      p_property_expr();

      if (peek() != tENDCASE)
         consume(tSEMI);
   } while (not_at_token(tENDCASE, tSEMI, tRPAREN));

   consume(tENDCASE);
}

static void p_property_operand(void)
{
   // An operand of property_expr or sequence_expr with its prefix operators

   BEGIN("property expression");

   for (;;) {
      switch (peek()) {
      case tNOT:
      case tBANG:
      case tTILDE:
      case tPLUS:
      case tMINUS:
      case tAMP:
      case tBAR:
      case tCARET:
      case tTILDEAMP:
      case tTILDEBAR:
      case tTILDECARET:
      case tPLUSPLUS:
      case tMINUSMINUS:
      case tPOSEDGE:
      case tNEGEDGE:
      case tEDGE:
         consume(peek());
         continue;
      case tAT:
         p_clocking_event();
         continue;
      case tCYCLEDLY:
         p_cycle_delay_range();
         continue;
      case tID:
         if (scan_property_abort(1)) {
            p_identifier();
            consume(tLPAREN);
            p_property_expr();
            consume(tRPAREN);
            continue;
         }
         else if (!scan_property_prefix(1)) {
            p_property_primary();
            return;
         }
         // Fall-through
      case tALWAYS:
         consume(peek());
         if (optional(tLSQUARE)) {
            p_const_or_range_expression();
            consume(tRSQUARE);
         }
         continue;
      case tIF:
         consume(tIF);
         consume(tLPAREN);
         p_property_expr();
         consume(tRPAREN);

         p_property_expr();

         if (optional(tELSE))
            p_property_expr();
         return;
      case tCASE:
         p_property_case();
         return;
      default:
         p_property_primary();
         return;
      }
   }
}

static bool p_property_operator(void)
{
   // Returns true if there is an operator which takes a right operand.  The
   // precedence is not needed to find the end of the expression.

   int prec;
   switch (peek()) {
   case tAND:
   case tOR:
   case tIFF:
   case tIFIMPL:
   case tSUFFIXOVR:
   case tSUFFIXNON:
      consume(peek());
      return true;
   case tCYCLEDLY:
      return true;   // The delay belongs to the right operand
   case tHASH:
      // #-# and #=#
      consume(tHASH);
      one_of(tMINUS, tEQ);
      consume(tHASH);
      return true;
   case tLT:
      consume(tLT);
      optional(tIFIMPL);   // The operator <->
      return true;
   case tID:
      if (!scan_property_infix(1))
         return false;
      p_identifier();
      return true;
   default:
      if (!peek_binary_operator(&prec))
         return false;
      consume(peek());
      return true;
   }
}

static void p_property_expr(void)
{
   // sequence_expr
   //   | strong ( sequence_expr )
   //   | weak ( sequence_expr )
   //   | ( property_expr )
   //   | not property_expr
   //   | property_expr or property_expr
   //   | property_expr and property_expr
   //   | sequence_expr |-> property_expr
   //   | sequence_expr |=> property_expr
   //   | if ( expression_or_dist ) property_expr [ else property_expr ]
   //   | case ( expression_or_dist ) property_case_item
   //       { property_case_item } endcase
   //   | sequence_expr #-# property_expr
   //   | sequence_expr #=# property_expr
   //   | nexttime property_expr
   //   | nexttime [ constant expression ] property_expr
   //   | s_nexttime property_expr
   //   | s_nexttime [ constant_expression ] property_expr
   //   | always property_expr
   //   | always [ cycle_delay_const_range_expression ] property_expr
   //   | s_always [ constant_range ] property_expr
   //   | s_eventually property_expr
   //   | eventually [ constant_range ] property_expr
   //   | s_eventually [ cycle_delay_const_range_expression ] property_expr
   //   | property_expr until property_expr
   //   | property_expr s_until property_expr
   //   | property_expr until_with property_expr
   //   | property_expr s_until_with property_expr
   //   | property_expr implies property_expr
   //   | property_expr iff property_expr
   //   | accept_on ( expression_or_dist ) property_expr
   //   | reject_on ( expression_or_dist ) property_expr
   //   | sync_accept_on ( expression_or_dist ) property_expr
   //   | sync_reject_on ( expression_or_dist ) property_expr
   //   | property_instance
   //   | clocking_event property_expr

   // sequence_expr ::=
   //   cycle_delay_range sequence_expr { cycle_delay_range sequence_expr }
   //   | sequence_expr cycle_delay_range sequence_expr
   //       { cycle_delay_range sequence_expr }
   //   | expression_or_dist [ boolean_abbrev ]
   //   | sequence_instance [ sequence_abbrev ]
   //   | ( sequence_expr { , sequence_match_item } ) [ sequence_abbrev ]
   //   | sequence_expr and sequence_expr
   //   | sequence_expr intersect sequence_expr
   //   | sequence_expr or sequence_expr
   //   | first_match ( sequence_expr { , sequence_match_item } )
   //   | expression_or_dist throughout sequence_expr
   //   | sequence_expr within sequence_expr
   //   | clocking_event sequence_expr

   BEGIN("property expression");

   p_property_operand();

   for (;;) {
      if (optional(tQUESTION)) {
         p_property_expr();
         consume(tCOLON);
         p_property_expr();
      }
      else if (optional(tINSIDE))
         p_distribution_list();
      else if (scan_dist(1)) {
         p_identifier();
         p_distribution_list();
      }
      else if (p_property_operator())
         p_property_operand();
      else
         break;
   }
}

static void p_property_spec(void)
{
   // [ clocking_event ] [ disable iff ( expression_or_dist ) ] property_expr

   BEGIN("property spec");

   if (peek() == tAT)
      p_clocking_event();

   if (optional(tDISABLE)) {
      consume(tIFF);
      consume(tLPAREN);
      p_property_expr();
      consume(tRPAREN);
   }

   p_property_expr();
}

static void p_property_port_item(void)
{
   // { attribute_instance } [ local [ property_lvar_port_direction ] ]
   //   property_formal_type formal_port_identifier { variable_dimension }
   //   [ = property_actual_arg ]

   // Also used for assertion_variable_declaration

   BEGIN("formal argument");

   token_t last;
   do {
      while (peek() == tATTRBEGIN)
         p_attribute_instance();

      last = one_of(tID, tREG, tLOGIC, tBIT, tBYTE, tSHORTINT, tSVINT,
                    tLONGINT, tINTEGER, tTIME, tSVREAL, tSHORTREAL, tREALTIME,
                    tSTRINGK, tEVENT, tCHANDLE, tSIGNED, tUNSIGNED, tVAR,
                    tINPUT, tOUTPUT, tINOUT, tPROPERTY, tSEQUENCE);
      if (last == -1)
         return;

      while (last == tID && optional(tSCOPE))
         p_identifier();

      while (optional(tLSQUARE)) {
         if (peek() != tRSQUARE)
            p_const_or_range_expression();
         consume(tRSQUARE);
      }
   } while (not_at_token(tCOMMA, tRPAREN, tEQ, tSEMI));

   if (last != tID)
      consume(tID);   // The name is missing

   if (optional(tEQ))
      p_sequence_match_item();
}

static void p_property_port_list(void)
{
   // property_port_item { , property_port_item }

   BEGIN("list of formal arguments");

   consume(tLPAREN);

   if (peek() != tRPAREN) {
      do {
         p_property_port_item();
      } while (optional(tCOMMA));
   }

   consume(tRPAREN);
}

static bool scan_assertion_variable(void)
{
   // True for the declaration of a local variable in the body of a property
   // or sequence

   int n = 1;
   if (peek() == tVAR)
      return true;
   else if (scan_type_keyword()) {
      do {
         n++;
      } while (peek_nth(n) == tSIGNED || peek_nth(n) == tUNSIGNED);
   }
   else if (peek() == tID && !scan_property_prefix(1)) {
      n = 2;
      while (peek_nth(n) == tSCOPE)
         n += 2;
   }
   else
      return false;

   while (peek_nth(n) == tLSQUARE) {
      for (int depth = 1; depth > 0;) {
         if (++n == TOKENQ_SIZE - 2)
            return false;

         switch (peek_nth(n)) {
         case tLSQUARE: depth++; break;
         case tRSQUARE: depth--; break;
         case tSEMI:
         case tEOF:     return false;
         }
      }
      n++;
   }

   return peek_nth(n) == tID && !scan_property_infix(n) && !scan_dist(n);
}

static void p_property_declaration(void)
{
   // property property_identifier [ ( [ property_port_list ] ) ] ;
   //   { assertion_variable_declaration } property_spec [ ; ]
   //   endproperty [ : property_identifier ]

   // sequence sequence_identifier [ ( [ sequence_port_list ] ) ] ;
   //   { assertion_variable_declaration } sequence_expr [ ; ]
   //   endsequence [ : sequence_identifier ]

   const bool is_sequence = peek() == tSEQUENCE;

   BEGIN(is_sequence ? "sequence declaration" : "property declaration");

   consume(is_sequence ? tSEQUENCE : tPROPERTY);

   ident_t id = p_identifier();
   vlog_symtab_put_skipped(symtab, id, is_sequence ? "sequence" : "property");

   check_item_t item = {
      .kind = is_sequence ? CHECK_ITEM_SEQUENCE : CHECK_ITEM_PROPERTY,
      .name = id,
   };

   if (peek() == tLPAREN) {
      start_recording(&item.ports);
      p_property_port_list();
      stop_recording();

      // Without the parentheses
      if (item.ports.count >= 2) {
         free_tokens(&item.ports, item.ports.count - 1);
         memmove(item.ports.items, item.ports.items + 1,
                 (item.ports.count - 1) * sizeof(tokenq_t));
         item.ports.count--;
      }
   }

   consume(tSEMI);

   while (scan_assertion_variable()) {
      item.reason = "local variables are not supported";

      do {
         p_property_port_item();
      } while (optional(tCOMMA));

      consume(tSEMI);
   }

   start_recording(&item.body);

   if (is_sequence)
      p_property_expr();
   else
      p_property_spec();

   stop_recording();

   if (in_clocking) {
      free_tokens(&item.ports, 0);
      free_tokens(&item.body, 0);
   }
   else
      add_check_item(item);

   optional(tSEMI);

   const token_t end = is_sequence ? tENDSEQUENCE : tENDPROPERTY;
   if (!consume(end)) {
      while (not_at_token(end, tENDMODULE, tENDINTERFACE, tENDPROGRAM,
                          tENDPACKAGE))
         skip_token();

      if (!optional(end))
         return;
   }

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (name != id)
         parse_error(&state.last_loc, "%pQ does not match %s name %pQ", name,
                     is_sequence ? "sequence" : "property", id);
   }
}

static bool scan_let_declaration(void)
{
   // The word could also be the name of a module

   if (peek() != tID || !icmp(peek_ident(1), "let") || peek_nth(2) != tID)
      return false;
   else if (peek_nth(3) != tLPAREN)
      return peek_nth(3) == tEQ;

   int depth = 1;
   for (int n = 4; n < TOKENQ_SIZE - 2; n++) {
      switch (peek_nth(n)) {
      case tLPAREN:
         depth++;
         break;
      case tRPAREN:
         if (--depth == 0)
            return peek_nth(n + 1) == tEQ;
         break;
      case tSEMI:
      case tEOF:
         return false;
      }
   }

   return true;
}

static bool scan_plain_let(void)
{
   // True if the expression can also be used outside of assertions: the
   // arguments do not have a type and all names are known

   ident_t formals[16];
   int nformals = 0, n = 3;

   if (peek_nth(3) == tLPAREN) {
      int depth = 1;
      for (n = 4; depth > 0; n++) {
         if (n >= TOKENQ_SIZE - 2)
            return false;

         const token_t before = peek_nth(n - 1), tok = peek_nth(n);
         if (depth == 1 && (before == tCOMMA || n == 4) && tok != tRPAREN) {
            const token_t after = peek_nth(n + 1);
            if (tok != tID || nformals == ARRAY_LEN(formals)
                || (after != tCOMMA && after != tRPAREN && after != tEQ))
               return false;

            formals[nformals++] = peek_ident(n);
         }
         else if (tok == tLPAREN || tok == tLBRACE || tok == tLSQUARE)
            depth++;
         else if (tok == tRPAREN || tok == tRBRACE || tok == tRSQUARE)
            depth--;
      }
   }

   for (; peek_nth(n) != tSEMI; n++) {
      if (n >= TOKENQ_SIZE - 2)
         return false;

      switch (peek_nth(n)) {
      case tEOF:
         return false;
      case tSYSTASK:
         if (is_sampled_value_function(peek_ident(n)))
            return false;
         break;
      case tID:
         {
            const token_t before = peek_nth(n - 1);
            if (before == tDOT || before == tSCOPE)
               break;

            ident_t id = peek_ident(n);
            bool known = peek_nth(n + 1) == tSCOPE
               || vlog_symtab_query(symtab, id) != NULL;
            for (int i = 0; i < nformals && !known; i++)
               known = formals[i] == id;

            if (!known)
               return false;
         }
         break;
      }
   }

   return true;
}

static void p_let_declaration(vlog_node_t parent)
{
   // let let_identifier [ ( [ let_port_list ] ) ] = expression ;

   BEGIN("let declaration");

   if (scan_plain_let()) {
      consume(tID);

      vlog_node_t v = vlog_new(V_FUNC_DECL);
      vlog_set_ident(v, p_identifier());

      vlog_symtab_push(symtab, v);

      if (optional(tLPAREN)) {
         if (peek() != tRPAREN) {
            vlog_node_t dt = logic_type();
            do {
               vlog_node_t p = vlog_new(V_LOCAL_DECL);
               vlog_set_ident(p, p_identifier());
               vlog_set_type(p, dt);

               if (optional(tEQ))
                  vlog_set_value(p, p_expression());

               vlog_set_loc(p, &state.last_loc);
               vlog_symtab_put(symtab, p);
               vlog_add_port(v, p);
            } while (optional(tCOMMA));
         }

         consume(tRPAREN);
      }

      consume(tEQ);

      vlog_node_t r = vlog_new(V_RETURN);
      vlog_set_value(r, p_expression());
      vlog_add_stmt(v, r);

      vlog_symtab_pop(symtab);

      consume(tSEMI);

      vlog_set_loc(v, CURRENT_LOC);
      vlog_symtab_put(symtab, v);

      if (parent != NULL && vlog_kind(parent) == V_PACKAGE)
         vlog_add_decl(parent, v);   // Can be imported

      return;
   }

   consume(tID);

   vlog_symtab_put_skipped(symtab, p_identifier(), "let expression");

   if (peek() == tLPAREN)
      p_property_port_list();

   consume(tEQ);

   p_property_expr();

   consume(tSEMI);
}

static void skip_until_semi(void)
{
   // Drop the tokens up to a semicolon outside of brackets

   int depth = 0;
   while (not_at_token(tEND, tENDMODULE, tENDINTERFACE, tENDPROGRAM,
                       tENDPACKAGE, tENDGENERATE, tENDCASE, tENDCLOCKING,
                       tENDTASK, tENDFUNCTION, tELSE, tMODULE, tINITIAL,
                       tALWAYS, tALWAYSCOMB, tALWAYSFF, tALWAYSLATCH)) {
      switch (peek()) {
      case tLPAREN:
      case tLSQUARE:
      case tLBRACE:
         depth++;
         break;
      case tRPAREN:
      case tRSQUARE:
      case tRBRACE:
         if (depth-- == 0) {
            consume(tSEMI);   // Mismatched bracket
            return;
         }
         break;
      case tSEMI:
         if (depth == 0) {
            consume(tSEMI);
            return;
         }
         break;
      }

      skip_token();
   }

   consume(depth == 0 ? tSEMI : tRPAREN);
}

static void p_skipped_parens(void)
{
   // The condition or header of a statement

   BEGIN("statement");

   if (!consume(tLPAREN))
      return;

   for (int depth = 1; depth > 0;) {
      switch (peek()) {
      case tLPAREN:
         depth++;
         break;
      case tRPAREN:
         depth--;
         break;
      case tEOF:
      case tBEGIN:
      case tEND:
      case tENDMODULE:
         consume(tRPAREN);
         return;
      }

      skip_token();
   }
}

static void p_skipped_timing_control(void)
{
   // delay_or_event_control | cycle_delay

   BEGIN("timing control");

   if (one_of(tAT, tHASH, tCYCLEDLY) == tAT && optional(tTIMES))
      return;

   switch (peek()) {
   case tLPAREN:
      p_skipped_parens();
      break;
   case tID:
      do {
         p_identifier();
      } while (optional(tDOT) || optional(tSCOPE));
      break;
   case tPARENSTAR:
   case tUNSNUM:
   case tNUMBER:
   case tREAL:
   case tTIMELIT:
   case tONESTEP:
      skip_token();
      break;
   default:
      one_of(tLPAREN, tID, tUNSNUM, tREAL, tTIMELIT);
      break;
   }
}

static void p_skipped_action_block(void)
{
   // statement_or_null | [ statement ] else statement_or_null

   BEGIN("action block");

   if (peek() != tELSE)
      p_skipped_statement();

   if (optional(tELSE))
      p_skipped_statement();
}

static void p_skipped_case(void)
{
   // case_keyword ( case_expression ) [ matches | inside ]
   //    case_item { case_item } endcase

   BEGIN("case statement");

   one_of(tCASE, tCASEX, tCASEZ);
   p_skipped_parens();
   optional(tINSIDE);

   while (not_at_token(tENDCASE, tEND, tENDMODULE)) {
      if (optional(tDEFAULT))
         optional(tCOLON);
      else {
         do {
            if (optional(tLSQUARE)) {
               p_const_or_range_expression();
               consume(tRSQUARE);
            }
            else
               p_property_expr();
         } while (optional(tCOMMA));

         consume(tCOLON);
      }

      p_skipped_statement();
   }

   consume(tENDCASE);
}

static void p_skipped_statement(void)
{
   // statement_or_null

   // Only finds the end of the statement

   BEGIN("statement");

   if (peek() == tID && peek_nth(2) == tCOLON) {
      consume(tID);
      consume(tCOLON);
   }

   while (peek() == tATTRBEGIN)
      p_attribute_instance();

   if (scan(tUNIQUE, tUNIQUE0, tPRIORITY))
      consume(peek());

   switch (peek()) {
   case tBEGIN:
   case tFORK:
      {
         const bool fork = one_of(tBEGIN, tFORK) == tFORK;

         if (optional(tCOLON))
            p_identifier();

         while (not_at_token(tEND, tJOIN, tJOINANY, tJOINNONE, tENDMODULE,
                             tENDINTERFACE, tENDPROGRAM, tENDPACKAGE))
            p_skipped_statement();

         if (fork)
            one_of(tJOIN, tJOINANY, tJOINNONE);
         else
            consume(tEND);

         if (optional(tCOLON))
            p_identifier();
      }
      break;
   case tIF:
      consume(tIF);
      p_skipped_parens();
      p_skipped_action_block();
      break;
   case tCASE:
   case tCASEX:
   case tCASEZ:
      p_skipped_case();
      break;
   case tFOR:
   case tFOREACH:
   case tWHILE:
   case tREPEAT:
      consume(peek());
      p_skipped_parens();
      p_skipped_statement();
      break;
   case tWAIT:
      if (peek_nth(2) != tLPAREN)
         skip_until_semi();   // Wait for the end of processes
      else {
         consume(tWAIT);
         p_skipped_parens();
         p_skipped_statement();
      }
      break;
   case tFOREVER:
      consume(tFOREVER);
      p_skipped_statement();
      break;
   case tDO:
      consume(tDO);
      p_skipped_statement();
      consume(tWHILE);
      p_skipped_parens();
      consume(tSEMI);
      break;
   case tAT:
   case tHASH:
   case tCYCLEDLY:
      p_skipped_timing_control();
      p_skipped_statement();
      break;
   case tASSERT:
   case tASSUME:
   case tCOVER:
      consume(peek());
      if (optional(tHASH))
         consume(tUNSNUM);
      else if (scan(tFINAL, tPROPERTY, tSEQUENCE))
         consume(peek());
      p_skipped_parens();
      p_skipped_action_block();
      break;
   default:
      skip_until_semi();
      break;
   }
}

static bool is_before(const loc_t *a, const loc_t *b)
{
   return a->file_ref == b->file_ref
      && (a->first_line < b->first_line
          || (a->first_line == b->first_line
              && a->first_column < b->first_column));
}

static void add_skipped_assertion(vlog_node_t parent, vlog_node_t v,
                                  const char *reason)
{
   // The node is only used to report the assertions which are not checked

   if (opt_get_int(OPT_NO_ASSERTIONS))
      return;

   if (skipped_count++ == 0 || is_before(vlog_loc(v), &skipped_loc)) {
      skipped_loc = *vlog_loc(v);

      free(skipped_reason);
      skipped_reason = reason != NULL ? xstrdup(reason) : NULL;
   }

   if (parent != NULL)
      vlog_add_stmt(parent, v);
}

static void p_concurrent_assertion_statement(ident_t label, vlog_node_t parent,
                                             const char *reason)
{
   // assert_property_statement | assume_property_statement
   //   | cover_property_statement | cover_sequence_statement
   //   | restrict_property_statement

   // assert property ( property_spec ) action_block
   // assume property ( property_spec ) action_block
   // cover property ( property_spec ) statement_or_null
   // cover sequence ( [ clocking_event ] [ disable iff
   //    ( expression_or_dist ) ] sequence_expr ) statement_or_null
   // restrict property ( property_spec ) ;

   BEGIN("concurrent assertion statement");

   const token_t kind = one_of(tASSERT, tASSUME, tCOVER, tRESTRICT);

   vlog_node_t v;
   switch (kind) {
   case tCOVER:  v = vlog_new(V_COVER); break;
   case tASSUME: v = vlog_new(V_ASSUME); break;
   default:      v = vlog_new(V_ASSERT); break;
   }

   vlog_set_ident(v, label ?: default_label("assert"));

   bool is_sequence = false;
   if (kind == tCOVER)
      is_sequence = one_of(tPROPERTY, tSEQUENCE) == tSEQUENCE;
   else
      consume(tPROPERTY);

   pending_check_t pc = { .node = v, .parent = parent, .reason = reason };
   if (is_sequence)
      pc.reason = "cover sequence is not supported";

   consume(tLPAREN);

   start_recording(&pc.tokens);
   p_property_spec();
   stop_recording();

   if (peek() != tRPAREN) {
      free_tokens(&pc.tokens, 0);

      const bool at_end = peek() == tSEMI;
      consume(tRPAREN);   // Also drops the unexpected token
      if (!at_end)
         drop_tokens_until(&state, tSEMI);
      return;
   }

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);

   start_recording(&pc.action);

   switch (kind) {
   case tRESTRICT:
      consume(tSEMI);
      break;
   case tCOVER:
      p_skipped_statement();
      break;
   default:
      p_skipped_action_block();
      break;
   }

   stop_recording();

   if (kind == tRESTRICT || opt_get_int(OPT_NO_ASSERTIONS)) {
      // The first is never checked in simulation, see 1800-2023 section
      // 16.14.4
      free_tokens(&pc.tokens, 0);
      free_tokens(&pc.action, 0);
   }
   else if (parent == NULL) {
      free_tokens(&pc.tokens, 0);
      free_tokens(&pc.action, 0);
      add_skipped_assertion(parent, v, reason);
   }
   else
      APUSH(pending_checks, pc);
}

static void p_expect_property_statement(vlog_node_t parent)
{
   // expect ( property_spec ) action_block

   BEGIN("expect statement");

   p_identifier();

   vlog_node_t v = vlog_new(V_ASSERT);
   vlog_set_ident(v, default_label("expect"));

   consume(tLPAREN);

   p_property_spec();

   if (peek() != tRPAREN) {
      const bool at_end = peek() == tSEMI;
      consume(tRPAREN);   // Also drops the unexpected token
      if (!at_end)
         drop_tokens_until(&state, tSEMI);
      return;
   }

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);

   // This changes when the following statements are executed
   warn_at(CURRENT_LOC, "sorry, the expect statement is not supported and "
           "does not wait for the property");

   p_skipped_action_block();

   add_skipped_assertion(parent, v, "expect is not supported");
}

static bool scan_clocking_declaration(void)
{
   switch (peek()) {
   case tCLOCKING:
      return true;
   case tDEFAULT:
      return peek_nth(2) == tCLOCKING;
   case tID:
      return peek_nth(2) == tCLOCKING && icmp(peek_ident(1), "global");
   default:
      return false;
   }
}

static void p_clocking_declaration(void)
{
   // [ default ] clocking [ clocking_identifier ] clocking_event ;
   //      { clocking_item } endclocking [ : clocking_identifier ]
   //   | global clocking [ clocking_identifier ] clocking_event ;
   //      endclocking [ : clocking_identifier ]
   //   | default clocking clocking_identifier ;

   BEGIN("clocking declaration");

   const bool is_default = optional(tDEFAULT);
   if (!is_default)
      optional(tID);   // The word global

   consume(tCLOCKING);

   check_item_t item = { .kind = CHECK_ITEM_CLOCKING };

   if (peek() == tID) {
      item.name = p_identifier();
      if (is_default && peek() == tSEMI) {
         // The event of a clocking block which is declared somewhere else
         tokenq_t ref = {
            .token = tID,
            .lval  = { .ident = item.name },
            .loc   = state.last_loc
         };
         consume(tSEMI);

         item.kind = CHECK_ITEM_DEFAULT_CLOCK;
         item.name = NULL;
         APUSH(item.body, ref);
         add_check_item(item);
         return;
      }

      vlog_symtab_put_skipped(symtab, item.name, "clocking block");
   }

   start_recording(&item.body);
   p_clocking_event();
   stop_recording();

   // Without the @ token
   if (item.body.count > 1) {
      item.body.count--;
      memmove(item.body.items, item.body.items + 1,
              item.body.count * sizeof(tokenq_t));
   }

   if (is_default) {
      check_item_t copy = { .kind = CHECK_ITEM_DEFAULT_CLOCK };
      copy_tokens(&copy.body, &item.body, 0, item.body.count);
      add_check_item(copy);
   }

   if (item.name != NULL)
      add_check_item(item);
   else
      free_tokens(&item.body, 0);

   consume(tSEMI);

   in_clocking = true;

   while (not_at_token(tENDCLOCKING, tENDMODULE, tENDINTERFACE,
                       tENDPROGRAM)) {
      switch (peek()) {
      case tPROPERTY:
      case tSEQUENCE:
         p_property_declaration();
         break;
      case tDEFAULT:
      case tINPUT:
      case tOUTPUT:
      case tINOUT:
         skip_until_semi();
         break;
      default:
         if (scan_let_declaration())
            p_let_declaration(NULL);
         else {
            one_of(tDEFAULT, tINPUT, tOUTPUT, tINOUT, tPROPERTY, tSEQUENCE,
                   tENDCLOCKING);
            drop_tokens_until(&state, tSEMI);
         }
         break;
      }
   }

   in_clocking = false;

   consume(tENDCLOCKING);

   if (optional(tCOLON))
      p_identifier();
}

static void p_default_disable(void)
{
   // default disable iff expression_or_dist ;

   BEGIN("default disable declaration");

   consume(tDEFAULT);
   consume(tDISABLE);
   consume(tIFF);

   check_item_t item = { .kind = CHECK_ITEM_DEFAULT_DISABLE };

   start_recording(&item.body);
   p_property_expr();
   stop_recording();

   add_check_item(item);

   consume(tSEMI);
}

static const struct {
   const char *name;
   int         op;
   bool        immediate;   // Would disable immediate assertions
} assertion_controls[] = {
   { "$assertcontrol", -1, true },
   { "$asserton", SVA_CONTROL_ON, false },
   { "$assertoff", SVA_CONTROL_OFF, true },
   { "$assertkill", SVA_CONTROL_KILL, true },
   { "$assertpasson", SVA_CONTROL_PASS_ON, false },
   { "$assertpassoff", SVA_CONTROL_PASS_OFF, true },
   { "$assertfailon", SVA_CONTROL_FAIL_ON, false },
   { "$assertfailoff", SVA_CONTROL_FAIL_OFF, true },
   { "$assertnonvacuouson", -1, false },
   { "$assertvacuousoff", -1, false },
};

static bool scan_assertion_control(void)
{
   if (peek() != tSYSTASK)
      return false;

   for (int i = 0; i < ARRAY_LEN(assertion_controls); i++) {
      if (icmp(peek_ident(1), assertion_controls[i].name))
         return true;
   }

   return false;
}

static vlog_node_t empty_statement(void)
{
   vlog_node_t v = vlog_new(V_SEQ_BLOCK);
   vlog_set_loc(v, &state.last_loc);
   return v;
}

static vlog_node_t p_assertion_control(void)
{
   // assert_control_task

   // assert_task [ ( levels [ , list_of_scopes_or_assertions ] ) ] ;

   BEGIN("assertion control task");

   ident_t id = p_system_tf_identifier();

   int op = -1;
   for (int i = 0; i < ARRAY_LEN(assertion_controls); i++) {
      if (!icmp(id, assertion_controls[i].name))
         continue;

      op = assertion_controls[i].op;
      if (assertion_controls[i].immediate)
         warn_at(&state.last_loc, "sorry, %s has no effect on immediate "
                 "assertions", istr(id));
   }

   vlog_node_t v = vlog_new(V_SYS_TCALL);
   vlog_set_ident(v, id);
   vlog_set_subkind(v, V_SYSTF_ASSERT_CONTROL);

   token_list_t args = AINIT;
   if (peek() == tLPAREN) {
      start_recording(&args);
      p_property_list_of_arguments();
      stop_recording();
   }

   vlog_set_loc(v, CURRENT_LOC);
   consume(tSEMI);

   const unsigned end = args.count > 0 ? args.count - 1 : 0;
   int64_t levels = 0;
   unsigned pos = 1;
   if (pos < end && AGET(args, pos).token != tCOMMA) {
      const tokenq_t *t = AREF(args, pos);
      if (t->token == tUNSNUM && find_comma(&args, pos, end) == pos + 1)
         levels = strtoll(t->lval.str, NULL, 10);
      else
         op = -1;
   }

   if (op >= 0)
      vlog_add_param(v, make_number(op | (MIN(levels, 0x7fff) << 8),
                                    vlog_loc(v)));

   for (pos = find_comma(&args, pos, end) + 1; op >= 0 && pos < end; ) {
      LOCAL_TEXT_BUF tb = tb_new();
      const unsigned comma = find_comma(&args, pos, end);
      for (; pos < comma; pos++) {
         const tokenq_t *t = AREF(args, pos);
         switch (t->token) {
         case tID:      tb_istr(tb, t->lval.ident); break;
         case tDOT:     tb_append(tb, '.'); break;
         case tLSQUARE: tb_append(tb, '['); break;
         case tRSQUARE: tb_append(tb, ']'); break;
         case tUNSNUM:  tb_cat(tb, t->lval.str); break;
         default:       op = -1; break;
         }
      }

      if (tb_len(tb) > 0) {
         vlog_node_t s = vlog_new(V_STRING);
         vlog_set_number(s, number_from_string(tb_get(tb), tb_len(tb)));
         vlog_set_loc(s, vlog_loc(v));
         vlog_add_param(v, s);
      }

      pos = comma + 1;
   }

   free_tokens(&args, 0);

   if (op < 0) {
      warn_at(vlog_loc(v), "sorry, this use of %s has no effect", istr(id));
      return empty_statement();
   }

   return v;
}

static vlog_node_t p_procedural_assertion_statement(ident_t id)
{
   // concurrent_assertion_statement | immediate_assertion_statement
   //   | checker_instantiation

   BEGIN("procedural assertion statement");

   switch (peek_nth(2)) {
   case tPROPERTY:
   case tSEQUENCE:
      p_concurrent_assertion_statement(id, vlog_symtab_static_scope(symtab),
                                       "assertions in procedures are not "
                                       "supported");
      return empty_statement();
   default:
      return p_immediate_assertion_statement();
   }
}

static bool scan_unique_case(void)
{
   switch (peek_nth(2)) {
   case tCASE:
   case tCASEX:
   case tCASEZ:
      return true;
   default:
      return false;
   }
}

static vlog_node_t p_method_call_statement(vlog_node_t call)
{
   // method_call

   EXTEND("method call");

   vlog_node_t v = vlog_new(V_BASSIGN);
   vlog_set_loc(v, vlog_loc(call));

   if (vlog_is_string_update(call)) {
      // The method returns the new value of the variable
      vlog_set_target(v, vlog_value(call));
      vlog_set_value(v, call);
      return v;
   }

   if (vlog_subkind(call) == V_METHOD_ARRAY_DELETE
       && vlog_assoc_dim(vlog_value(call)) == NULL
       && !vlog_has_assoc_select(vlog_value(call))) {
      vlog_node_t empty = vlog_new(V_PATTERN_EXPR);
      vlog_set_type(empty, vlog_value_type(vlog_value(call)));
      vlog_set_loc(empty, vlog_loc(call));

      vlog_set_target(v, vlog_value(call));
      vlog_set_value(v, empty);
      return v;
   }

   if (vlog_subkind(call) != V_METHOD_USER && !vlog_is_blocking_method(call)
       && vlog_subkind(call) != V_METHOD_KEY_PUT
       && (vlog_kind(call) != V_ARRAY_METHOD
           || !vlog_is_array_update(call)))
      warn_at(vlog_loc(call), "ignoring result of method %pQ called as a "
              "statement", vlog_ident(call));

   vlog_node_t vc = vlog_new(V_VOID_CALL);
   vlog_set_loc(vc, vlog_loc(call));
   vlog_set_value(vc, call);
   return vc;
}

static vlog_node_t p_statement_item(ident_t id)
{
   // blocking_assignment ; | nonblocking_assignment ;
   //   | procedural_continuous_assignment ; | case_statement
   //   | conditional_statement | inc_or_dec_expression ;
   //   | subroutine_call_statement | disable_statement
   //   | event_trigger | loop_statement | jump_statement
   //   | par_block | procedural_timing_control_statement
   //   | seq_block | wait_statement | procedural_assertion_statement
   //   | clocking_drive ; | randsequence_statement | randcase_statement
   //   | expect_property_statement

   BEGIN("statement item");

   switch (peek()) {
   case tID:
      if (peek_nth(2) == tLPAREN && icmp(peek_ident(1), "expect")
          && peek_reference() == NULL) {
         p_expect_property_statement(vlog_symtab_static_scope(symtab));
         return empty_statement();
      }
      else if (peek_nth(2) != tEQ && peek_nth(2) != tLE
               && icmp(peek_ident(1), "randcase") && peek_reference() == NULL)
         return p_randcase_statement();

      switch (peek_nth(peek_scope() + 2)) {
      case tLPAREN:
      case tSEMI:
      case tATTRBEGIN:
         return p_subroutine_call_statement();
      case tLSQUARE:
      case tDOT:
         if (scan_hier_index_call(true))
            return p_subroutine_call_statement();
         else if (scan_hier_tf_name()) {
            switch (peek_after_hier_name()) {
            case tLPAREN:
            case tSEMI:
               return p_subroutine_call_statement();
            default:
               break;
            }
         }
         // Fall-through
      default:
      variable:
         {
            vlog_node_t lhs = p_variable_lvalue(), v;

            switch (peek()) {
            case tSEMI:
               if (vlog_kind(lhs) == V_METHOD_CALL
                   || vlog_kind(lhs) == V_ARRAY_METHOD) {
                  v = p_method_call_statement(lhs);
                  break;
               }
               else if (vlog_kind(lhs) == V_SYS_FCALL
                        && vlog_subkind(lhs) == V_SYSTF_SIZE) {
                  // The size method of an array is replaced by this
                  warn_at(vlog_loc(lhs), "ignoring result of method 'size' "
                          "called as a statement");

                  v = vlog_new(V_VOID_CALL);
                  vlog_set_loc(v, vlog_loc(lhs));
                  vlog_set_value(v, lhs);
                  break;
               }
               else if (vlog_kind(lhs) == V_REF
                        && vlog_ident(lhs) == error_marker()) {
                  v = empty_statement();   // Was earlier error
                  break;
               }
               else if (vlog_kind(lhs) == V_USER_FCALL
                        || vlog_kind(lhs) == V_USER_TCALL) {
                  vlog_change_kind(lhs, V_USER_TCALL);
                  v = lhs;
                  break;
               }
               else if (vlog_kind(lhs) == V_SYS_FCALL) {
                  v = randomize_statement(lhs);
                  break;
               }
               v = p_blocking_assignment(lhs);
               break;
            case tLE:
               v = p_nonblocking_assignment(lhs);
               break;
            case tPLUSPLUS:
            case tMINUSMINUS:
               v = p_inc_or_dec_expression(lhs);
               break;
            default:
               v = p_blocking_assignment(lhs);
               break;
            }

            consume(tSEMI);
            return v;
         }
      }
   case tSUPER:
      if (peek_nth(2) == tDOT && peek_nth(3) == tNEW) {
         consume(tSUPER);
         consume(tDOT);
         consume(tNEW);

         parse_error(CURRENT_LOC, "super.new must be the first statement in "
                     "the constructor of a class");

         if (optional(tLPAREN)) {
            vlog_node_t call = vlog_new(V_USER_FCALL);
            vlog_set_ident(call, error_marker());
            p_list_of_arguments(call);
            consume(tRPAREN);
         }

         consume(tSEMI);
         return empty_statement();
      }
      // Fall-through
   case tTHIS:
      goto variable;
   case tLBRACE:
      {
         vlog_node_t lhs = p_variable_lvalue(), v;

         if (peek() == tLE)
            v = p_nonblocking_assignment(lhs);
         else
            v = p_blocking_assignment(lhs);

         consume(tSEMI);
         return v;
      }
   case tTICK:
      return p_pattern_assignment();
   case tDISABLE:
      return p_disable_statement();
   case tAT:
   case tHASH:
      return p_procedural_timing_control_statement();
   case tBEGIN:
      return p_seq_block(id);
   case tFORK:
      return p_par_block(id);
   case tSYSTASK:
      if (scan_assertion_control())
         return p_assertion_control();
      // Fall-through
   case tVOID:
      return p_subroutine_call_statement();
   case tUNIQUE:
   case tUNIQUE0:
   case tPRIORITY:
      if (scan_unique_case())
         return p_case_statement();
      // Fall-through
   case tIF:
      return p_conditional_statement();
   case tFOREVER:
   case tWHILE:
   case tREPEAT:
   case tDO:
   case tFOR:
   case tFOREACH:
      return p_loop_statement();
   case tWAIT:
      return p_wait_statement();
   case tCASE:
   case tCASEX:
   case tCASEZ:
      return p_case_statement();
   case tIFIMPL:
   case tNBTRIGGER:
      return p_event_trigger();
   case tASSIGN:
   case tDEASSIGN:
   case tFORCE:
   case tRELEASE:
      {
         vlog_node_t v = p_procedural_continuous_assignment();
         consume(tSEMI);
         return v;
      }
   case tRETURN:
   case tBREAK:
   case tCONTINUE:
      return p_jump_statement();
   case tASSERT:
   case tASSUME:
   case tCOVER:
   case tRESTRICT:
      return p_procedural_assertion_statement(id);
   case tPLUSPLUS:
   case tMINUSMINUS:
      {
         vlog_node_t v = p_inc_or_dec_expression(NULL);
         consume(tSEMI);
         return v;
      }
   default:
      one_of(tID, tAT, tHASH, tBEGIN, tFORK, tSYSTASK, tVOID, tIF, tFOREVER,
             tWHILE, tREPEAT, tDO, tFOR, tWAIT, tCASE, tCASEX, tCASEZ, tIFIMPL,
             tNBTRIGGER, tASSIGN, tDEASSIGN, tFORCE, tRELEASE, tRETURN, tASSERT,
             tASSUME, tCOVER, tRESTRICT, tUNIQUE,
             tUNIQUE0, tPRIORITY, tBREAK, tCONTINUE, tFOREACH, tPLUSPLUS,
             tMINUSMINUS);
      drop_tokens_until(&state, tSEMI);
      return vlog_new(V_SEQ_BLOCK);  // Dummy statement
   }
}

static void find_block_cb(vlog_node_t v, void *context)
{
   bool *found = context;

   switch (vlog_kind(v)) {
   case V_SEQ_BLOCK:
   case V_FORK:
   case V_DISABLE:
      *found = true;
      break;
   default:
      break;
   }
}

static vlog_node_t p_labelled_statement(ident_t id)
{
   // The label is the name of a block around the statement, see 1800-2023
   // section 9.3.5

   EXTEND("statement");

   vlog_node_t b = vlog_new(V_SEQ_BLOCK);
   vlog_set_ident(b, id);
   vlog_set_loc(b, &state.last_loc);

   vlog_symtab_push(symtab, b);
   vlog_symtab_put(symtab, b);

   vlog_node_t s = p_statement_item(id);
   vlog_add_stmt(b, s);

   vlog_symtab_pop(symtab);

   if (vlog_kind(s) == V_ASSERT) {
      // Usually only the name of the assertion
      bool found = false;
      vlog_visit(s, find_block_cb, &found);

      if (!found) {
         vlog_symtab_put_label(symtab, b);
         return s;
      }
   }

   vlog_symtab_put_block(symtab, b, b);

   return b;
}

static vlog_node_t p_statement(void)
{
   // [ block_identifier : ] { attribute_instance } statement_item

   BEGIN("statement");

   ident_t id = NULL;
   if (peek() == tID && peek_nth(2) == tCOLON) {
      id = p_identifier();
      consume(tCOLON);
   }

   optional_attributes();

   if (id == NULL)
      return p_statement_item(NULL);

   switch (peek()) {
   case tBEGIN:
   case tFORK:
      return p_statement_item(id);
   case tASSERT:
   case tASSUME:
   case tCOVER:
   case tRESTRICT:
      if (peek_nth(2) == tPROPERTY || peek_nth(2) == tSEQUENCE)
         return p_statement_item(id);
      // Fall-through
   default:
      return p_labelled_statement(id);
   }
}

static vlog_node_t p_statement_or_null(void)
{
   // statement | { attribute_instance } ;

   BEGIN("statement or null");

   skip_over_attributes();

   if (optional(tSEMI)) {
      last_attr = NULL;
      return NULL;
   }
   else
      return p_statement();
}

static void check_program_item(const char *what)
{
   // See 1800-2023 section 24.3

   if (in_program)
      parse_error(&state.last_loc, "a program cannot contain %s", what);
}

static bool is_free_name(const token_list_t *list, unsigned pos)
{
   // True for an identifier that is not a member or in a package

   if (AGET(*list, pos).token != tID)
      return false;
   else if (pos == 0)
      return true;

   switch (AGET(*list, pos - 1).token) {
   case tDOT:
   case tSCOPE:
      return false;
   default:
      return true;
   }
}

static bool is_scoped_name(const token_list_t *list, unsigned pos)
{
   return pos + 2 < list->count && AGET(*list, pos + 1).token == tSCOPE
      && AGET(*list, pos + 2).token == tID;
}

static bool is_assertion_word(ident_t id)
{
   static const char *const words[] = {
      "throughout", "within", "intersect", "until", "s_until", "until_with",
      "s_until_with", "implies", "nexttime", "s_nexttime", "s_always",
      "eventually", "s_eventually", "accept_on", "reject_on",
      "sync_accept_on", "sync_reject_on", "first_match", "strong", "weak",
      "dist", "untyped",
   };

   for (int i = 0; i < ARRAY_LEN(words); i++) {
      if (icmp(id, words[i]))
         return vlog_symtab_query(symtab, id) == NULL;
   }

   return false;
}

static void check_item_names(const check_item_t *it, const token_list_t *list,
                             const formal_list_t *formals)
{
   // The tokens of a property or sequence can only be used in another scope
   // if all names have the same meaning there

   vlog_node_t pack = NULL;
   if (it->package != NULL
       && ((pack = find_package(it->package_name)) == NULL
           || vlog_ident(pack) != it->package)) {
      not_checked("package of %s not found", istr(it->name));
      return;
   }

   for (unsigned i = 0; i < list->count; i++) {
      if (!is_free_name(list, i) || is_scoped_name(list, i))
         continue;

      ident_t id = AGET(*list, i).lval.ident;

      bool found = false;
      for (int j = 0; !found && formals != NULL && j < formals->count; j++)
         found = AGET(*formals, j).name == id;

      if (found)
         continue;

      vlog_node_t here = vlog_symtab_query(symtab, id), there;
      if (pack != NULL)
         there = vlog_symtab_query_package(symtab, pack, id);
      else if (it->scope == NULL)
         there = vlog_symtab_query_unit(symtab, id);
      else
         there = vlog_symtab_query_scope(symtab, it->scope, id);

      if (here != there) {
         not_checked("name %s in the declaration of %s is not visible where "
                     "this is used", istr(id), istr(it->name));
         return;
      }
   }
}

static bool find_formals(const check_item_t *it, formal_list_t *formals)
{
   // Find the names, types and default values of the formal arguments

   unsigned type_first = 0, type_last = 0;
   for (unsigned pos = 0; pos < it->ports.count; ) {
      const unsigned end = find_comma(&(it->ports), pos, it->ports.count);

      unsigned eq = pos;
      while (eq < end && AGET(it->ports, eq).token != tEQ) {
         switch (AGET(it->ports, eq).token) {
         case tLSQUARE:
         case tLPAREN:
         case tLBRACE:
            eq = skip_brackets(&(it->ports), eq);
            break;
         default:
            eq++;
            break;
         }
      }

      if (eq == pos || AGET(it->ports, eq - 1).token != tID) {
         not_checked("formal arguments of %s are not supported",
                     istr(it->name));
         return false;
      }

      if (eq - pos > 1) {   // Otherwise the same type as the last one
         type_first = pos;
         type_last = eq - 1;
      }

      formal_t new = {
         .name        = AGET(it->ports, eq - 1).lval.ident,
         .type_first  = type_first,
         .type_last   = type_last,
         .value_first = MIN(eq + 1, end),
         .value_last  = end,
      };
      APUSH(*formals, new);

      pos = end + 1;
   }

   return true;
}

static void put_actual(token_list_t *out, const check_item_t *it,
                       const formal_t *f, const loc_t *loc)
{
   // Replace the name of a formal argument

   const token_list_t *ports = &(it->ports);

   bool is_event = false;
   if (out->count > 0) {
      switch (ATOP(*out).token) {
      case tAT:
      case tPOSEDGE:
      case tNEGEDGE:
      case tEDGE:
         is_event = true;
         break;
      case tLPAREN:
         is_event = out->count > 1
            && AGET(*out, out->count - 2).token == tAT;
         break;
      default:
         break;
      }
   }

   if (is_event || f->type_first == f->type_last) {
      if (f->actual.count == 1)
         copy_tokens(out, &(f->actual), 0, 1);
      else {
         put_token(out, tLPAREN, loc);
         copy_tokens(out, &(f->actual), 0, f->actual.count);
         put_token(out, tRPAREN, loc);
      }
      return;
   }

   // The actual is converted to the type of the formal, see 1800-2023
   // section 16.8.1

   const token_t type = AGET(*ports, f->type_first).token;
   const unsigned ntype = f->type_last - f->type_first;

   switch (type) {
   case tPROPERTY:
   case tSEQUENCE:
   case tEVENT:
      if (ntype != 1)
         break;

      put_token(out, tLPAREN, loc);
      copy_tokens(out, &(f->actual), 0, f->actual.count);
      put_token(out, tRPAREN, loc);
      return;
   case tID:
      if (ntype == 1
          && icmp(AGET(*ports, f->type_first).lval.ident, "untyped")) {
         put_token(out, tLPAREN, loc);
         copy_tokens(out, &(f->actual), 0, f->actual.count);
         put_token(out, tRPAREN, loc);
         return;
      }
      break;
   case tREG:
   case tLOGIC:
   case tBIT:
   case tBYTE:
   case tSHORTINT:
   case tSVINT:
   case tLONGINT:
   case tINTEGER:
      if (ntype == 1) {
         put_token(out, tLPAREN, loc);
         put_token(out, type, loc);
         put_token(out, tTICK, loc);
         put_token(out, tLPAREN, loc);
         copy_tokens(out, &(f->actual), 0, f->actual.count);
         put_token(out, tRPAREN, loc);
         put_token(out, tRPAREN, loc);
         return;
      }
      else if (type == tLOGIC || type == tREG) {
         // One packed dimension
         unsigned first = f->type_first + 1;
         token_t sign = tUNSIGNED;
         if (AGET(*ports, first).token == tSIGNED
             || AGET(*ports, first).token == tUNSIGNED)
            sign = AGET(*ports, first++).token;

         unsigned colon = first;
         while (colon < f->type_last && AGET(*ports, colon).token != tCOLON)
            colon++;

         if (first == f->type_last || colon == f->type_last
             || AGET(*ports, first).token != tLSQUARE
             || skip_brackets(ports, first) != f->type_last)
            break;

         // sign ' ( ( ( left ) - ( right ) + 1 ) ' ( actual ) )
         put_token(out, tLPAREN, loc);
         put_token(out, sign, loc);
         put_token(out, tTICK, loc);
         put_token(out, tLPAREN, loc);
         put_token(out, tLPAREN, loc);
         put_token(out, tLPAREN, loc);
         copy_tokens(out, ports, first + 1, colon);
         put_token(out, tRPAREN, loc);
         put_token(out, tMINUS, loc);
         put_token(out, tLPAREN, loc);
         copy_tokens(out, ports, colon + 1, f->type_last - 1);
         put_token(out, tRPAREN, loc);
         put_token(out, tPLUS, loc);

         tokenq_t one = {
            .token = tUNSNUM, .lval = { .str = xstrdup("1") }, .loc = *loc
         };
         APUSH(*out, one);

         put_token(out, tRPAREN, loc);
         put_token(out, tTICK, loc);
         put_token(out, tLPAREN, loc);
         copy_tokens(out, &(f->actual), 0, f->actual.count);
         put_token(out, tRPAREN, loc);
         put_token(out, tRPAREN, loc);
         put_token(out, tRPAREN, loc);
         return;
      }
      break;
   default:
      break;
   }

   not_checked("type of argument %s of %s is not supported", istr(f->name),
               istr(it->name));
}

static void expand_tokens(const token_list_t *in, unsigned first, unsigned last,
                          const check_item_t *owner,
                          const formal_list_t *formals, int depth,
                          token_list_t *out);

static unsigned expand_instance(const token_list_t *in, unsigned pos,
                                const check_item_t *it,
                                const check_item_t *owner,
                                const formal_list_t *outer, int depth,
                                token_list_t *out)
{
   // Copy the body of a property or sequence with the actual arguments.
   // Returns the position after the instance.

   const loc_t *loc = &(AREF(*in, pos)->loc);
   if (is_scoped_name(in, pos))
      pos += 2;
   pos++;

   if (it->reason != NULL)
      not_checked("%s in %s", it->reason, istr(it->name));

   if (depth > MAX_EXPAND_DEPTH || out->count > MAX_EXPAND_TOKENS) {
      not_checked("property or sequence %s is too large or recursive",
                  istr(it->name));
      return pos;
   }

   formal_list_t formals = AINIT;
   if (!find_formals(it, &formals))
      goto out;

   if (pos < in->count && AGET(*in, pos).token == tLPAREN) {
      const unsigned end = skip_brackets(in, pos) - 1;
      unsigned nth = 0;
      for (pos++; pos < end; nth++) {
         const unsigned comma = find_comma(in, pos, end);

         formal_t *f = NULL;
         unsigned first = pos, last = comma;
         if (AGET(*in, pos).token == tDOT) {
            for (int i = 0; f == NULL && i < formals.count; i++) {
               if (AGET(formals, i).name == AGET(*in, pos + 1).lval.ident)
                  f = AREF(formals, i);
            }

            first = pos + 3;
            last = comma - 1;
         }
         else if (nth < formals.count)
            f = AREF(formals, nth);

         if (f == NULL) {
            not_checked("wrong arguments for %s", istr(it->name));
            goto out;
         }

         if (first < last)
            expand_tokens(in, first, last, owner, outer, depth, &(f->actual));

         pos = comma + 1;
      }

      pos = end + 1;
   }

   for (int i = 0; i < formals.count; i++) {
      formal_t *f = AREF(formals, i);
      if (f->actual.count > 0)
         continue;
      else if (f->value_first == f->value_last) {
         not_checked("argument %s of %s is missing", istr(f->name),
                     istr(it->name));
         goto out;
      }

      expand_tokens(&(it->ports), f->value_first, f->value_last, it, NULL,
                    depth + 1, &(f->actual));
   }

   if (pos < in->count && AGET(*in, pos).token == tDOT) {
      not_checked("methods of sequences are not supported");
      goto out;
   }

   check_item_names(it, &(it->body), &formals);

   put_token(out, tLPAREN, loc);
   expand_tokens(&(it->body), 0, it->body.count, it, &formals, depth + 1, out);
   put_token(out, tRPAREN, loc);

 out:
   for (int i = 0; i < formals.count; i++)
      free_tokens(&(AREF(formals, i)->actual), 0);
   ACLEAR(formals);

   return pos;
}

static void expand_tokens(const token_list_t *in, unsigned first, unsigned last,
                          const check_item_t *owner,
                          const formal_list_t *formals, int depth,
                          token_list_t *out)
{
   for (unsigned i = first; i < last && check_reason == NULL; ) {
      const tokenq_t *t = AREF(*in, i);

      if (i == first ? t->token != tID : !is_free_name(in, i)) {
         APUSH(*out, copy_token(t));
         i++;
         continue;
      }

      const bool scoped = is_scoped_name(in, i);

      const formal_t *f = NULL;
      for (int j = 0; !scoped && f == NULL && formals != NULL
              && j < formals->count; j++) {
         if (AGET(*formals, j).name == t->lval.ident)
            f = AREF(*formals, j);
      }

      if (f != NULL) {
         put_actual(out, owner, f, &(t->loc));
         i++;
         continue;
      }

      ident_t name = scoped ? AGET(*in, i + 2).lval.ident : t->lval.ident;
      ident_t package = scoped ? t->lval.ident : NULL;
      const check_item_t *it = NULL;
      if (scoped || vlog_symtab_query(symtab, name) == NULL)
         it = find_check_item(owner, package, name);

      if (it == NULL) {
         APUSH(*out, copy_token(t));
         i++;
      }
      else if (it->kind != CHECK_ITEM_CLOCKING)
         i = expand_instance(in, i, it, owner, formals, depth, out);
      else {
         // The event of a clocking block
         const token_t last_tok = out->count > 0 ? ATOP(*out).token : tEOF;
         if (last_tok != tAT
             && (last_tok != tLPAREN || out->count < 2
                 || AGET(*out, out->count - 2).token != tAT)) {
            not_checked("signals of clocking block %s are not supported",
                        istr(name));
            return;
         }

         check_item_names(it, &(it->body), NULL);
         put_token(out, tLPAREN, &(t->loc));
         copy_tokens(out, &(it->body), 0, it->body.count);
         put_token(out, tRPAREN, &(t->loc));
         i += scoped ? 3 : 1;
      }
   }
}

static void check_token_names(const token_list_t *list)
{
   // Look for names which are not declared and for operators which are only
   // names for the scanner

   for (unsigned i = 0; i < list->count && check_reason == NULL; i++) {
      if (AGET(*list, i).token == tLSQUARE && i + 1 < list->count) {
         switch (AGET(*list, i + 1).token) {
         case tEQ:
         case tIFIMPL:
            not_checked("repetition with [= or [-> is not supported");
            break;
         default:
            break;
         }
      }

      if (!is_free_name(list, i))
         continue;

      ident_t id = AGET(*list, i).lval.ident;
      if (is_scoped_name(list, i)) {
         if (!is_unit_prefix(id) && find_package(id) == NULL)
            not_checked("package %s not found", istr(id));
      }
      else if (is_assertion_word(id))
         not_checked("%s is not supported", istr(id));
      else if (vlog_symtab_query(symtab, id) == NULL)
         not_checked("no visible declaration for %s", istr(id));
   }
}

static vlog_node_t event_of_clock(vlog_node_t ctrl)
{
   return vlog_params(ctrl) == 1 ? vlog_param(ctrl, 0) : NULL;
}

static bool same_clock(vlog_node_t a, vlog_node_t b)
{
   if (a == NULL || b == NULL)
      return false;
   else if (vlog_subkind(a) != vlog_subkind(b))
      return false;

   const int nparams = vlog_params(a);
   if (vlog_params(b) != nparams)
      return false;

   for (int i = 0; i < nparams; i++) {
      if (!vlog_equal_node(vlog_param(a, i), vlog_param(b, i)))
         return false;
   }

   return vlog_equal_node(vlog_value(a), vlog_value(b));
}

static void find_locals_cb(vlog_node_t v, void *context)
{
   hset_t *set = context;
   switch (vlog_kind(v)) {
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
   case V_LOCALPARAM:
   case V_FUNC_DECL:
      hset_insert(set, v);
      break;
   default:
      break;
   }
}

static void check_function_cb(vlog_node_t v, void *context)
{
   // The function must only depend on the arguments: the other variables
   // would not have the sampled values

   sampled_func_t *sf = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v))
         sf->reject = true;
      else {
         vlog_node_t d = vlog_ref(v);
         switch (vlog_kind(d)) {
         case V_VAR_DECL:
         case V_NET_DECL:
         case V_PORT_DECL:
         case V_LOCAL_DECL:
            if (!hset_contains(sf->locals, d))
               sf->reject = true;
            break;
         default:
            break;
         }
      }
      break;
   case V_USER_FCALL:
      if (!vlog_has_ref(v) || vlog_has_value(v)
          || vlog_kind(vlog_ref(v)) != V_FUNC_DECL)
         sf->reject = true;
      else if (!hset_contains(sf->locals, vlog_ref(v))) {
         vlog_node_t d = vlog_ref(v);
         hset_insert(sf->locals, d);
         vlog_visit(d, find_locals_cb, sf->locals);
         vlog_visit(d, check_function_cb, sf);
      }
      break;
   case V_HIER_REF:
   case V_USER_TCALL:
   case V_SYS_TCALL:
   case V_METHOD_CALL:
   case V_FORK:
   case V_TIMING:
      sf->reject = true;
      break;
   case V_TF_PORT_DECL:
      if (vlog_subkind(v) != V_PORT_INPUT)
         sf->reject = true;
      break;
   default:
      break;
   }
}

static bool is_sample_var(vlog_node_t d)
{
   if (clocked == NULL)
      return false;

   for (int i = 0; i < clocked->samples.count; i++) {
      if (vlog_ref(vlog_target(AGET(clocked->samples, i))) == d)
         return true;
   }

   return false;
}

static void check_sampled_cb(vlog_node_t v, void *context)
{
   // Find the parts of an expression which cannot be evaluated with the
   // sampled values

   const char **reason = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v))
         *reason = "a name which is declared later";
      else {
         vlog_node_t d = vlog_ref(v);
         switch (vlog_kind(d)) {
         case V_VAR_DECL:
            if (is_sample_var(d))
               break;
            else if (!vlog_is_package_var(d)
                     && vlog_symtab_declaring_scope(symtab, d) == NULL)
               *reason = "a variable declared in a procedure";
            else if (!vlog_has_samples(d))
               *reason = "a variable of this type";
            break;
         case V_PORT_DECL:
         case V_NET_DECL:
            if (!vlog_has_samples(d))
               *reason = "a net of this type";
            break;
         case V_PARAM_DECL:
         case V_LOCALPARAM:
         case V_SPECPARAM:
         case V_GENVAR_DECL:
         case V_ENUM_NAME:
         case V_TYPE_DECL:
         case V_FUNC_DECL:
            break;
         case V_LOCAL_DECL:
         case V_TF_PORT_DECL:
            *reason = "a variable declared in a procedure";
            break;
         default:
            *reason = "a name of this kind";
            break;
         }
      }
      break;
   case V_USER_FCALL:
      {
         sampled_func_t sf = { .locals = hset_new(16) };
         check_function_cb(v, &sf);
         hset_free(sf.locals);

         if (sf.reject)
            *reason = "a function which uses more than its arguments";
      }
      break;
   case V_SYS_FCALL:
      switch (vlog_subkind(v)) {
      case V_SYSTF_NONE:
         if (!icmp(vlog_ident(v), "$time") && !icmp(vlog_ident(v), "$stime"))
            *reason = "this system function";
         break;
      case V_SYSTF_CAST:
         *reason = "this system function";
         break;
      default:
         break;
      }
      break;
   case V_HIER_REF:
   case V_MOD_REF:
   case V_NUMBER:
   case V_REAL:
   case V_STRING:
   case V_UNARY:
   case V_BINARY:
   case V_COND_EXPR:
   case V_MIN_TYP_MAX:
   case V_CONCAT:
   case V_CAST:
   case V_INSIDE:
   case V_VALUE_RANGE:
   case V_PART_SELECT:
   case V_BIT_SELECT:
   case V_MEMBER_REF:
   case V_PATTERN_EXPR:
   case V_PATTERN_ITEM:
   case V_DATA_TYPE:
   case V_DIMENSION:
   case V_EMPTY:
      break;
   default:
      *reason = "an expression of this kind";
      break;
   }
}

static bool check_sampled_expr(vlog_node_t v)
{
   const char *reason = NULL;
   vlog_visit(v, check_sampled_cb, &reason);

   if (reason == NULL)
      return true;

   parse_error(vlog_loc(v), "sorry, %s cannot be used in an expression with "
               "sampled values", reason);
   return false;
}

static void copy_nodes_cb(vlog_node_t v, void *context)
{
   hset_insert(context, v);
}

static bool copy_nodes_pred(vlog_node_t v, void *context)
{
   return hset_contains(context, v);
}

static void find_variable_cb(vlog_node_t v, void *context)
{
   bool *found = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v))
         *found = true;
      else {
         switch (vlog_kind(vlog_ref(v))) {
         case V_PARAM_DECL:
         case V_LOCALPARAM:
         case V_GENVAR_DECL:
         case V_ENUM_NAME:
            break;
         default:
            *found = true;
            break;
         }
      }
      break;
   case V_SYS_FCALL:
      *found |= vlog_subkind(v) == V_SYSTF_NONE;
      break;
   case V_NUMBER:
   case V_UNARY:
   case V_BINARY:
   case V_COND_EXPR:
   case V_CONCAT:
   case V_CAST:
   case V_DATA_TYPE:
   case V_DIMENSION:
   case V_USER_FCALL:
      break;
   default:
      *found = true;
      break;
   }
}

static bool is_constant_count(vlog_node_t v)
{
   // The value of parameters is not known before elaboration

   bool found = false;
   vlog_visit(v, find_variable_cb, &found);
   return !found;
}

static vlog_node_t copy_expression(vlog_node_t v)
{
   hset_t *set = hset_new(16);
   vlog_visit(v, copy_nodes_cb, set);
   vlog_node_t copy = vlog_copy(v, copy_nodes_pred, set);
   hset_free(set);
   return copy;
}

static vlog_node_t add_sample(vlog_node_t value, vlog_node_t depth,
                              vlog_node_t gate, const loc_t *loc)
{
   // Variable with the value of the expression some clock ticks ago or at
   // the current tick if there is no number

   vlog_node_t d = vlog_new(V_VAR_DECL);
   vlog_set_ident(d, ident_sprintf("past#%d", clocked->samples.count));
   vlog_set_type(d, vlog_type_of(copy_expression(value)));
   vlog_set_loc(d, loc);

   vlog_node_t target = vlog_new(V_REF);
   vlog_set_ident(target, vlog_ident(d));
   vlog_set_ref(target, d);
   vlog_set_loc(target, loc);

   vlog_node_t s = vlog_new(V_SAMPLE);
   vlog_set_target(s, target);
   vlog_set_value(s, value);
   vlog_add_param(s, depth ?: vlog_new(V_EMPTY));
   vlog_add_param(s, gate ?: vlog_new(V_EMPTY));
   vlog_set_loc(s, loc);

   APUSH(clocked->samples, s);

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, vlog_ident(d));
   vlog_set_ref(v, d);
   vlog_set_loc(v, loc);
   return v;
}

static vlog_node_t make_binary(vlog_binary_t op, vlog_node_t left,
                               vlog_node_t right, const loc_t *loc)
{
   vlog_node_t v = vlog_new(V_BINARY);
   vlog_set_subkind(v, op);
   vlog_set_left(v, left);
   vlog_set_right(v, right);
   vlog_set_loc(v, loc);
   return v;
}

static vlog_node_t make_bit(bool value, const loc_t *loc)
{
   vlog_node_t v = vlog_new(V_NUMBER);
   vlog_set_number(v, number_from_bool(value));
   vlog_set_loc(v, loc);
   return v;
}

static vlog_node_t p_sampled_value_function(vlog_node_t error, ident_t id)
{
   // $sampled ( expression )
   //   | $rose ( expression [ , [ clocking_event ] ] )
   //   | $fell ( expression [ , [ clocking_event ] ] )
   //   | $stable ( expression [ , [ clocking_event ] ] )
   //   | $changed ( expression [ , [ clocking_event ] ] )
   //   | $past ( expression1 [ , [ number_of_ticks ]
   //       [ , [ expression2 ] [ , [ clocking_event ] ] ] ] )

   // The first tokens were already consumed

   EXTEND("sampled value function");

   if (!consume(tLPAREN))
      return error;

   vlog_node_t value = p_expression(), depth = NULL, gate = NULL;

   const bool is_past = icmp(id, "$past");
   for (int nth = 0; optional(tCOMMA); nth++) {
      if (peek() == tCOMMA || peek() == tRPAREN)
         continue;
      else if (peek() == tAT)
         APUSH(clocked->events, p_event_control());
      else if (is_past && nth == 0)
         depth = p_expression();
      else if (is_past && nth == 1)
         gate = p_expression();
      else {
         parse_error(CURRENT_LOC, "too many arguments for %pQ", id);
         break;
      }
   }

   consume(tRPAREN);

   if (state.n_correct == 0 || !check_sampled_expr(value)
       || (gate != NULL && !check_sampled_expr(gate)))
      return error;

   vlog_set_loc(error, CURRENT_LOC);

   const loc_t *loc = vlog_loc(error);

   if (vlog_is_array(value) || vlog_is_real(value) || vlog_is_string(value)) {
      parse_error(loc, "sorry, %pQ is not supported for this type", id);
      return error;
   }

   if (is_past) {
      if (depth == NULL)
         depth = make_number(1, loc);
      else {
         int64_t n;
         if (vlog_kind(depth) == V_NUMBER && vlog_get_const(depth, &n)
             && n < 1) {
            parse_error(vlog_loc(depth), "number of clock ticks must be at "
                        "least one");
            return error;
         }
         else if (!is_constant_count(depth)) {
            parse_error(vlog_loc(depth), "number of clock ticks must be "
                        "constant");
            return error;
         }
      }

      return add_sample(value, depth, gate, loc);
   }

   const bool rose = icmp(id, "$rose"), fell = icmp(id, "$fell");
   if (rose || fell) {
      // Only the least significant bit
      vlog_node_t cast = vlog_new(V_CAST);
      vlog_set_subkind(cast, V_CAST_WIDTH);
      vlog_set_left(cast, make_number(1, loc));
      vlog_set_value(cast, value);
      vlog_set_loc(cast, loc);
      value = cast;
   }

   vlog_node_t now = add_sample(value, NULL, NULL, loc);
   if (icmp(id, "$sampled"))
      return now;

   vlog_node_t last = add_sample(copy_expression(now), make_number(1, loc),
                                 NULL, loc);

   if (rose || fell) {
      vlog_node_t left = make_binary(V_BINARY_CASE_EQ, now,
                                     make_bit(rose, loc), loc);
      vlog_node_t right = make_binary(V_BINARY_CASE_NEQ, last,
                                      make_bit(rose, loc), loc);
      return make_binary(V_BINARY_LOG_AND, left, right, loc);
   }
   else
      return make_binary(icmp(id, "$stable") ? V_BINARY_CASE_EQ
                         : V_BINARY_CASE_NEQ, now, last, loc);
}

static vlog_node_t new_property(vlog_property_kind_t kind, vlog_node_t left,
                                vlog_node_t right)
{
   vlog_node_t v = vlog_new(V_PROPERTY);
   vlog_set_subkind(v, kind);
   if (left != NULL)
      vlog_add_param(v, left);
   if (right != NULL)
      vlog_add_param(v, right);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool is_sequence(vlog_node_t v)
{
   return vlog_subkind(v) < V_PROP_SEQUENCE;
}

static vlog_node_t as_property(vlog_node_t v)
{
   return is_sequence(v) ? new_property(V_PROP_SEQUENCE, v, NULL) : v;
}

static vlog_node_t as_sequence(vlog_node_t v)
{
   if (!is_sequence(v))
      parse_error(vlog_loc(v), "a property cannot be used as a sequence");

   return v;
}

static void set_check_clock(vlog_node_t ctrl)
{
   vlog_node_t event = event_of_clock(ctrl);
   if (event == NULL)
      parse_error(vlog_loc(ctrl), "sorry, a clock with more than one event is "
                  "not supported");
   else if (clocked->clock == NULL)
      clocked->clock = event;
   else if (!same_clock(event, clocked->clock))
      parse_error(vlog_loc(ctrl), "sorry, more than one clock is not "
                  "supported");
}

static void set_default_clock(void)
{
   // Called for the first part of the property that needs a clock tick

   clocked->started = true;

   if (clocked->clock == NULL && (clocked->clock = default_clock) == NULL)
      parse_error(CURRENT_LOC, "the property does not have a clock");
}

static bool scan_property_parens(void)
{
   // True if there is a sequence or property inside the parentheses rather
   // than an expression

   assert(peek() == tLPAREN);

   int depth = 0;
   for (unsigned i = replay_pos - queued_tokens(); i < replay->count; i++) {
      switch (AGET(*replay, i).token) {
      case tLPAREN:
         depth++;
         break;
      case tRPAREN:
         if (--depth == 0)
            return false;
         break;
      case tDOT:
         i++;   // Name of a method
         break;
      case tLSQUARE:
         switch (i + 1 < replay->count ? AGET(*replay, i + 1).token : tEOF) {
         case tTIMES:
         case tEQ:
         case tIFIMPL:
            return true;
         case tPLUS:
            if (i + 2 < replay->count
                && AGET(*replay, i + 2).token == tRSQUARE)
               return true;
            break;
         default:
            break;
         }
         break;
      case tCYCLEDLY:
      case tSUFFIXOVR:
      case tSUFFIXNON:
      case tAND:
      case tOR:
      case tNOT:
      case tAT:
      case tDISABLE:
         return true;
      default:
         break;
      }
   }

   return false;
}

static void p_check_range(vlog_node_t v, bool in_brackets)
{
   // constant_expression [ : constant_expression | : $ ]

   vlog_set_left(v, p_expression());

   if (in_brackets && optional(tCOLON)) {
      if (peek() == tDOLLAR && peek_nth(2) == tRSQUARE) {
         consume(tDOLLAR);
         vlog_set_value(v, vlog_new(V_EMPTY));
      }
      else if (peek() == tLPAREN && peek_nth(2) == tDOLLAR
               && peek_nth(3) == tRPAREN) {
         // Actual argument
         consume(tLPAREN);
         consume(tDOLLAR);
         consume(tRPAREN);
         vlog_set_value(v, vlog_new(V_EMPTY));
      }
      else
         vlog_set_value(v, p_expression());
   }

   if (!is_constant_count(vlog_left(v))
       || (vlog_has_value(v) && vlog_kind(vlog_value(v)) != V_EMPTY
           && !is_constant_count(vlog_value(v))))
      parse_error(CURRENT_LOC, "bounds of a delay or repetition must be "
                  "constant");
}

static vlog_node_t p_check_delay(vlog_node_t left)
{
   // cycle_delay_range sequence_expr

   BEGIN("cycle delay range");

   if (left == NULL)
      set_default_clock();

   vlog_node_t v = vlog_new(V_PROPERTY);
   vlog_set_subkind(v, left ? V_PROP_DELAY : V_PROP_START_DELAY);
   if (left != NULL)
      vlog_add_param(v, left);

   consume(tCYCLEDLY);

   if (optional(tLSQUARE)) {
      if (scan(tTIMES, tPLUS) && peek_nth(2) == tRSQUARE) {
         // ##[*] is ##[0:$] and ##[+] is ##[1:$]
         const bool plus = one_of(tTIMES, tPLUS) == tPLUS;
         vlog_set_left(v, make_number(plus, &state.last_loc));
         vlog_set_value(v, vlog_new(V_EMPTY));
      }
      else
         p_check_range(v, true);

      consume(tRSQUARE);
   }
   else if (optional(tLPAREN)) {
      p_check_range(v, false);
      consume(tRPAREN);
   }
   else if (peek() == tUNSNUM || peek() == tNUMBER)
      vlog_set_left(v, p_primary_literal());
   else {
      vlog_node_t d = NULL, ref = vlog_new(V_REF);
      if (peek_scope())
         d = p_package_scoped_identifier();
      vlog_set_ident(ref, d != NULL ? vlog_ident(d) : p_identifier());
      vlog_set_loc(ref, &state.last_loc);

      if (d != NULL)
         vlog_set_ref(ref, d);
      else
         vlog_symtab_lookup(symtab, ref);

      vlog_set_left(v, ref);

      if (state.n_correct > 0 && !is_constant_count(ref))
         parse_error(CURRENT_LOC, "delay must be constant");
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_check_primary(void)
{
   // expression | ( property_spec )

   BEGIN("property expression");

   vlog_node_t v;
   if (peek() == tLPAREN && scan_property_parens()) {
      const unsigned pos = replay_pos - queued_tokens();
      unsigned end = skip_brackets(replay, pos);
      while (end < replay->count && AGET(*replay, end).token == tRPAREN)
         end++;

      consume(tLPAREN);
      v = p_check_spec(!clocked->started && end == replay->count);
      consume(tRPAREN);
   }
   else {
      set_default_clock();

      vlog_node_t value = p_expression();
      if (state.n_correct > 0)
         check_sampled_expr(value);

      v = new_property(V_PROP_BOOL, NULL, NULL);
      vlog_set_value(v, value);
   }

   while (peek() == tLSQUARE && state.n_correct > 0) {
      if (!scan_boolean_abbrev() || peek_nth(2) == tEQ
          || peek_nth(2) == tIFIMPL) {
         parse_error(CURRENT_LOC, "sorry, this repetition is not supported");
         break;
      }

      vlog_node_t r = new_property(V_PROP_REPEAT, as_sequence(v), NULL);

      consume(tLSQUARE);

      const bool plus = one_of(tTIMES, tPLUS) == tPLUS;
      if (plus || peek() == tRSQUARE) {
         // [*] is [*0:$] and [+] is [*1:$]
         vlog_set_left(r, make_number(plus, &state.last_loc));
         vlog_set_value(r, vlog_new(V_EMPTY));
      }
      else
         p_check_range(r, true);

      consume(tRSQUARE);
      v = r;
   }

   return v;
}

static vlog_node_t p_check_sequence(void)
{
   // [ cycle_delay_range ] primary { cycle_delay_range primary }

   vlog_node_t v = NULL;
   do {
      if (peek() == tCYCLEDLY) {
         vlog_node_t delay = p_check_delay(v ? as_sequence(v) : NULL);
         vlog_add_param(delay, as_sequence(p_check_primary()));
         v = delay;
      }
      else
         v = p_check_primary();
   } while (peek() == tCYCLEDLY && state.n_correct > 0);

   return v;
}

static vlog_node_t p_check_not(void)
{
   if (optional(tNOT)) {
      vlog_node_t v = p_check_not();
      return new_property(V_PROP_NOT, as_property(v), NULL);
   }
   else
      return p_check_sequence();
}

static vlog_node_t p_check_and(void)
{
   vlog_node_t v = p_check_not();
   while (optional(tAND)) {
      vlog_node_t right = p_check_not();
      if (is_sequence(v) && is_sequence(right))
         v = new_property(V_PROP_SEQ_AND, v, right);
      else
         v = new_property(V_PROP_AND, as_property(v), as_property(right));
   }

   return v;
}

static vlog_node_t p_check_or(void)
{
   vlog_node_t v = p_check_and();
   while (optional(tOR)) {
      vlog_node_t right = p_check_and();
      if (is_sequence(v) && is_sequence(right))
         v = new_property(V_PROP_SEQ_OR, v, right);
      else
         v = new_property(V_PROP_OR, as_property(v), as_property(right));
   }

   return v;
}

static vlog_node_t p_check_property(void)
{
   // Uses the same precedence as 1800-2023 section 16.12

   vlog_node_t v = p_check_or();

   if (scan(tSUFFIXOVR, tSUFFIXNON)) {
      const bool overlap = one_of(tSUFFIXOVR, tSUFFIXNON) == tSUFFIXOVR;
      vlog_node_t right = as_property(p_check_spec(false));
      v = new_property(overlap ? V_PROP_OVERLAP : V_PROP_NEXT, as_sequence(v),
                       right);
   }

   return v;
}

static vlog_node_t p_check_spec(bool allow_disable)
{
   // [ clocking_event ] [ disable iff ( expression ) ] property_expr

   BEGIN("property spec");

   while (peek() == tAT && state.n_correct > 0)
      set_check_clock(p_event_control());

   if (optional(tDISABLE)) {
      if (!allow_disable || clocked->disable != NULL)
         parse_error(&state.last_loc, "sorry, disable iff is not supported "
                     "here");

      consume(tIFF);
      consume(tLPAREN);

      // The value is not sampled
      clocked_t *save = clocked;
      clocked = NULL;
      save->disable = p_expression();
      clocked = save;

      consume(tRPAREN);

      while (peek() == tAT && state.n_correct > 0)
         set_check_clock(p_event_control());
   }

   return p_check_property();
}

static void replay_property(void *arg)
{
   vlog_node_t v = arg;
   vlog_set_value(v, as_property(p_check_spec(true)));

   if (state.n_correct > 0 && peek() != tEOF)
      not_checked("%s is not supported here", token_str(peek()));
}

static void replay_event(void *arg)
{
   vlog_node_t *result = arg;

   BEGIN("clocking event");

   vlog_node_t ctrl = vlog_new(V_EVENT_CONTROL);
   p_event_expression(ctrl);
   *result = event_of_clock(ctrl);

   if (peek() != tEOF)
      parse_error(CURRENT_LOC, "invalid clocking event");
}

static void replay_disable(void *arg)
{
   vlog_node_t *result = arg;
   *result = p_expression();

   if (state.n_correct > 0 && peek() != tEOF)
      parse_error(CURRENT_LOC, "invalid disable condition");
}

static void replay_action(void *arg)
{
   vlog_node_t v = arg;

   if (vlog_subkind(v) == V_CHECK_COVER) {
      vlog_node_t s = p_statement_or_null();
      if (s != NULL && !(vlog_kind(s) == V_SEQ_BLOCK && vlog_stmts(s) == 0)) {
         vlog_node_t c0 = vlog_new(V_COND);
         vlog_add_stmt(c0, s);
         vlog_add_cond(v, c0);
      }
   }
   else
      p_action_block(v);

   if (state.n_correct > 0 && peek() != tEOF)
      parse_error(CURRENT_LOC, "invalid action block");
}

static void replay_check(void *arg)
{
   vlog_check(arg);
}

static void find_references_cb(vlog_node_t v, void *context)
{
   if (vlog_kind(v) == V_REF && vlog_has_ref(v))
      hset_insert(context, vlog_ref(v));
}

static void check_disable_cb(vlog_node_t v, void *context)
{
   // The condition is only evaluated when one of its signals changes

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         switch (vlog_kind(d)) {
         case V_VAR_DECL:
         case V_NET_DECL:
         case V_PORT_DECL:
            if (!vlog_has_samples(d))
               not_checked("a variable of this type is not supported in a "
                           "disable condition");
            break;
         default:
            break;
         }
      }
      break;
   case V_SYS_FCALL:
      if (vlog_subkind(v) == V_SYSTF_NONE)
         not_checked("%s is not supported in a disable condition",
                     istr(vlog_ident(v)));
      break;
   case V_METHOD_CALL:
   case V_ARRAY_METHOD:
      not_checked("a method is not supported in a disable condition");
      break;
   default:
      break;
   }
}

static vlog_node_t make_check_process(ident_t name, vlog_always_kind_t kind,
                                      vlog_node_t stmt, const loc_t *loc)
{
   vlog_node_t v = vlog_new(V_ALWAYS);
   vlog_set_subkind(v, kind);
   vlog_set_ident(v, name);
   vlog_add_stmt(v, stmt);
   vlog_set_loc(v, loc);
   return v;
}

static void add_disable_process(vlog_node_t parent, vlog_node_t check,
                                vlog_node_t value)
{
   // The disable condition can also become true between two ticks of the
   // clock

   vlog_visit(value, check_disable_cb, NULL);

   vlog_node_t v = vlog_new(V_CHECK);
   vlog_set_subkind(v, V_CHECK_DISABLE);
   vlog_set_ident(v, vlog_ident(check));
   vlog_set_value(v, value);
   vlog_set_loc(v, vlog_loc(value));

   ident_t name = ident_sprintf("%s#disable", istr(vlog_ident(check)));
   vlog_node_t p = make_check_process(name, V_ALWAYS_COMB, v, vlog_loc(value));

   token_list_t empty = AINIT;
   if (replay_tokens(&empty, replay_check, p))
      vlog_add_stmt(parent, p);
}

static vlog_node_t parse_default_disable(const check_item_t *it)
{
   if (it == NULL || check_reason != NULL)
      return NULL;

   check_item_names(it, &(it->body), NULL);
   check_token_names(&(it->body));

   vlog_node_t value = NULL;
   token_list_t copy = it->body;
   if (!replay_tokens(&copy, replay_disable, &value))
      return NULL;

   return value;
}

static vlog_node_t block_with_samples(clocked_t *cl, vlog_node_t clock)
{
   vlog_node_t b = vlog_new(V_SEQ_BLOCK);

   for (int i = 0; i < cl->samples.count; i++) {
      vlog_node_t s = AGET(cl->samples, i);
      if (clock != NULL)
         vlog_add_param(s, clock);

      vlog_add_decl(b, vlog_ref(vlog_target(s)));
      vlog_add_stmt(b, s);
   }

   return b;
}

static bool make_checked_assertion(pending_check_t *pc)
{
   // Returns false if the assertion cannot be checked

   static const vlog_check_kind_t kinds[] = {
      V_CHECK_ASSERT, V_CHECK_ASSUME, V_CHECK_COVER
   };

   const loc_t *loc = vlog_loc(pc->node);

   ident_t name = vlog_ident(pc->node);
   for (int i = 0; i < check_names.count; i++) {
      // Assertions from the same macro can have the same name
      if (AGET(check_names, i) == name) {
         name = ident_sprintf("%s#%d", istr(name), check_names.count);
         break;
      }
   }
   APUSH(check_names, name);

   vlog_node_t v = vlog_new(V_CHECK);
   vlog_set_ident(v, name);
   vlog_set_loc(v, loc);
   vlog_set_subkind(v, kinds[vlog_kind(pc->node) - V_ASSERT]);

   if (pc->reason != NULL) {
      not_checked("%s", pc->reason);
      return false;
   }

   default_clock = NULL;
   const check_item_t *dc = find_default_item(CHECK_ITEM_DEFAULT_CLOCK);
   if (dc != NULL) {
      if (dc->body.count == 1) {
         // May be the name of a clocking block
         ident_t name = AGET(dc->body, 0).lval.ident;
         const check_item_t *cb = find_check_item(dc, NULL, name);
         if (cb != NULL && cb->kind == CHECK_ITEM_CLOCKING)
            dc = cb;
      }

      check_item_names(dc, &(dc->body), NULL);
      check_token_names(&(dc->body));

      token_list_t copy = dc->body;
      if (!replay_tokens(&copy, replay_event, &default_clock)) {
         // Only a problem if the property does not have a clock
         free(check_reason);
         check_reason = NULL;
      }
   }

   clocked_t *save = clocked, cl = {};
   clocked = &cl;

   // Contains the labels of the action block
   vlog_node_t scope = vlog_new(V_SEQ_BLOCK);
   vlog_symtab_push(symtab, scope);

   token_list_t tokens = AINIT;
   expand_tokens(&(pc->tokens), 0, pc->tokens.count, NULL, NULL, 0, &tokens);
   check_token_names(&tokens);

   replay_tokens(&tokens, replay_property, v);
   free_tokens(&tokens, 0);

   replay_tokens(&(pc->action), replay_action, v);

   if (check_reason == NULL && cl.clock == NULL)
      not_checked("the property does not have a clock");

   for (int i = 0; i < cl.events.count; i++) {
      if (!same_clock(event_of_clock(AGET(cl.events, i)), cl.clock))
         not_checked("more than one clock is not supported");
   }

   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++) {
      if (vlog_may_suspend(vlog_cond(v, i)))
         not_checked("the action block may wait");
   }

   vlog_node_t process = NULL;
   if (check_reason == NULL) {
      vlog_node_t b = block_with_samples(&cl, NULL);
      vlog_add_stmt(b, v);
      vlog_set_loc(b, loc);

      vlog_node_t ctrl = vlog_new(V_EVENT_CONTROL);
      vlog_add_param(ctrl, copy_expression(cl.clock));
      vlog_set_loc(ctrl, vlog_loc(cl.clock));

      vlog_node_t timing = vlog_new(V_TIMING);
      vlog_set_value(timing, ctrl);
      vlog_add_stmt(timing, b);
      vlog_set_loc(timing, loc);

      process = make_check_process(vlog_ident(v), V_ALWAYS_PLAIN, timing, loc);

      token_list_t empty = AINIT;
      replay_tokens(&empty, replay_check, process);
   }

   vlog_symtab_pop(symtab);

   clocked = save;
   ACLEAR(cl.samples);
   ACLEAR(cl.events);

   vlog_node_t disable = cl.disable;
   if (disable == NULL)
      disable = parse_default_disable(
         find_default_item(CHECK_ITEM_DEFAULT_DISABLE));

   if (check_reason == NULL && disable != NULL)
      add_disable_process(pc->parent, v, disable);

   if (check_reason != NULL)
      return false;

   vlog_add_stmt(pc->parent, process);

   if (disable == NULL) {
      // There may be a default in an enclosing scope later
      open_check_t new = { .parent = pc->parent, .node = v };
      APUSH(open_checks, new);
   }

   return true;
}

static void process_checks(unsigned first_item)
{
   // Called at the end of a module or generate block

   vlog_node_t scope = vlog_symtab_static_scope(symtab);

   void *old_context;
   diag_consumer_t old_fn = diag_get_consumer(&old_context);

   while (pending_checks.count > 0
          && ATOP(pending_checks).parent == scope)
      APUSH(ready_checks, APOP(pending_checks));

   while (ready_checks.count > 0) {
      pending_check_t pc = APOP(ready_checks);

      diag_set_consumer(replay_diag_cb, NULL);
      const bool checked = make_checked_assertion(&pc);
      diag_set_consumer(old_fn, old_context);

      if (!checked)
         add_skipped_assertion(pc.parent, pc.node, check_reason);

      free(check_reason);
      check_reason = NULL;

      free_tokens(&(pc.tokens), 0);
      free_tokens(&(pc.action), 0);
   }

   // A default condition also applies to the generate blocks before it
   const check_item_t *dd = find_default_item(CHECK_ITEM_DEFAULT_DISABLE);
   if (dd != NULL && dd->scope == scope) {
      for (int i = 0; i < open_checks.count; i++) {
         open_check_t *oc = AREF(open_checks, i);
         if (oc->parent == scope)
            continue;

         diag_set_consumer(replay_diag_cb, NULL);

         vlog_node_t value = parse_default_disable(dd);
         if (value != NULL)
            add_disable_process(oc->parent, oc->node, value);

         diag_set_consumer(old_fn, old_context);

         if (check_reason != NULL) {
            error_at(vlog_loc(oc->node), "sorry, the default disable "
                     "condition cannot be used for this assertion: %s",
                     check_reason);
            free(check_reason);
            check_reason = NULL;
         }
      }

      ACLEAR(open_checks);
   }

   while (check_items.count > first_item) {
      check_item_t it = APOP(check_items);
      free_tokens(&(it.ports), 0);
      free_tokens(&(it.body), 0);
   }

   ACLEAR(check_names);

   if (vlog_kind(scope) != V_GEN_BLOCK)
      ACLEAR(open_checks);
}

static void reset_checks(void)
{
   for (int i = 0; i < pending_checks.count; i++) {
      pending_check_t *pc = AREF(pending_checks, i);
      free_tokens(&(pc->tokens), 0);
      free_tokens(&(pc->action), 0);
   }

   for (int i = 0; i < check_items.count; i++) {
      check_item_t *it = AREF(check_items, i);
      free_tokens(&(it->ports), 0);
      free_tokens(&(it->body), 0);
   }

   ACLEAR(check_names);
   ACLEAR(pending_checks);
   ACLEAR(check_items);
   ACLEAR(open_checks);
}

static vlog_node_t find_procedure_clock(vlog_node_t timing)
{
   // The clock of the sampled value functions in a procedure: when there is
   // more than one event this is the only one that is not used in the
   // statements, see 1800-2023 section 16.14.6

   if (vlog_kind(timing) != V_TIMING || vlog_stmts(timing) == 0)
      return NULL;

   vlog_node_t ctrl = vlog_value(timing);
   if (vlog_kind(ctrl) != V_EVENT_CONTROL)
      return NULL;

   vlog_node_t s0 = vlog_stmt(timing, 0);
   const int nevents = vlog_params(ctrl);
   if (nevents == 0 || vlog_may_suspend(s0))
      return NULL;
   else if (nevents == 1)
      return vlog_param(ctrl, 0);

   hset_t *used = hset_new(64);
   vlog_visit(s0, find_references_cb, used);

   vlog_node_t clock = NULL;
   int count = 0;
   for (int i = 0; i < nevents; i++) {
      vlog_node_t e = vlog_param(ctrl, i), value = vlog_value(e);
      if (vlog_params(e) > 0 || vlog_kind(value) != V_REF
          || !vlog_has_ref(value))
         count = nevents;   // Not supported
      else if (!hset_contains(used, vlog_ref(value))) {
         clock = e;
         count++;
      }
   }

   hset_free(used);
   return count == 1 ? clock : NULL;
}

static vlog_node_t add_samples(vlog_node_t stmt, clocked_t *cl)
{
   // Update the variables for the sampled value functions at the start of
   // the procedure

   vlog_node_t clock = find_procedure_clock(stmt);
   const loc_t *loc = vlog_loc(AGET(cl->samples, 0));

   if (clock == NULL) {
      parse_error(loc, "sorry, sampled value functions can only be used in "
                  "a procedure with one clock that does not wait");
      return stmt;
   }

   for (int i = 0; i < cl->events.count; i++) {
      if (!same_clock(event_of_clock(AGET(cl->events, i)), clock)) {
         parse_error(loc, "sorry, the clock of a sampled value function must "
                     "be the clock of the procedure");
         return stmt;
      }
   }

   vlog_node_t ctrl = vlog_value(stmt);
   vlog_node_t b = block_with_samples(cl, vlog_params(ctrl) > 1 ? clock : NULL);
   vlog_add_stmt(b, vlog_stmt(stmt, 0));
   vlog_set_loc(b, vlog_loc(vlog_stmt(stmt, 0)));

   vlog_node_t v = vlog_new(V_TIMING);
   vlog_set_value(v, ctrl);
   vlog_add_stmt(v, b);
   vlog_set_loc(v, vlog_loc(stmt));
   return v;
}

static vlog_node_t p_always_construct(void)
{
   // always_keyword statement

   BEGIN("always construct");

   vlog_node_t v = vlog_new(V_ALWAYS);

   switch (one_of(tALWAYS, tALWAYSCOMB, tALWAYSFF, tALWAYSLATCH)) {
   case tALWAYSCOMB:  vlog_set_subkind(v, V_ALWAYS_COMB);  break;
   case tALWAYSFF:    vlog_set_subkind(v, V_ALWAYS_FF);    break;
   case tALWAYSLATCH: vlog_set_subkind(v, V_ALWAYS_LATCH); break;
   default:           vlog_set_subkind(v, V_ALWAYS_PLAIN); break;
   }

   check_program_item("an always procedure");

   vlog_set_ident(v, default_label("always"));

   clocked_t cl = {};
   if (vlog_subkind(v) == V_ALWAYS_PLAIN || vlog_subkind(v) == V_ALWAYS_FF)
      clocked = &cl;

   vlog_node_t s = p_statement();

   clocked = NULL;

   if (cl.samples.count > 0)
      s = add_samples(s, &cl);

   ACLEAR(cl.samples);
   ACLEAR(cl.events);

   vlog_add_stmt(v, s);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_final_construct(void)
{
   // final function_statement

   BEGIN("final construct");

   consume(tFINAL);

   vlog_node_t v = vlog_new(V_FINAL);
   vlog_set_ident(v, default_label("final"));
   vlog_add_stmt(v, p_statement());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_initial_construct(void)
{
   // initial statement_or_null

   BEGIN("initial construct");

   consume(tINITIAL);

   vlog_node_t v = vlog_new(V_INITIAL);
   vlog_set_ident(v, default_label("initial"));

   if (in_program)
      vlog_set_flags(v, VLOG_F_PROGRAM);

   vlog_node_t s = p_statement_or_null();
   if (s != NULL)
      vlog_add_stmt(v, s);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_net_assignment(vlog_node_t delay, vlog_node_t strength)
{
   // net_lvalue = expression

   BEGIN("net assignment");

   vlog_symtab_set_implicit(symtab, implicit_kind);

   vlog_node_t v = vlog_new(V_ASSIGN);
   vlog_set_target(v, p_driven_net());
   vlog_set_ident(v, default_label("assign"));
   vlog_set_delay(v, delay);
   if (strength != NULL)
      vlog_add_param(v, strength);

   vlog_symtab_set_implicit(symtab, V_NET_NONE);

   consume(tEQ);

   vlog_set_value(v, p_pattern_or_expression(vlog_target(v)));
   check_concat_sizes(vlog_target(v), vlog_value(v));

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_list_of_net_assignments(vlog_node_t mod, vlog_node_t delay,
                                      vlog_node_t strength)
{
   // net_assignment { , net_assignment }

   BEGIN("list of net assignments");

   do {
      vlog_add_stmt(mod, p_net_assignment(delay, strength));
   } while (optional(tCOMMA));
}

static void p_continuous_assign(vlog_node_t mod)
{
   // assign [ drive_strength ] [ delay3 ] list_of_net_assignments ;
   //   | assign [ delay_control ] list_of_variable_assignments ;

   BEGIN("continuous assignment");

   consume(tASSIGN);

   vlog_node_t delay = NULL;
   vlog_node_t strength = NULL;
   if (peek() == tLPAREN)
      strength = p_drive_strength();

   if (peek() == tHASH)
      delay = p_delay3();

   p_list_of_net_assignments(mod, delay, strength);

   consume(tSEMI);
}

static vlog_net_kind_t p_net_type(void)
{
   // supply0 | supply1 | tri | triand | trior | trireg | tri0
   //   | tri1 | uwire | wire | wand | wor

   BEGIN("net type");

   switch (one_of(tWIRE, tUWIRE, tSUPPLY0, tSUPPLY1, tTRI, tTRIAND,
                  tTRIOR, tTRIREG, tTRI0, tTRI1, tWAND, tWOR)) {
   case tSUPPLY0: return V_NET_SUPPLY0;
   case tSUPPLY1: return V_NET_SUPPLY1;
   case tTRI:     return V_NET_TRI;
   case tTRIAND:  return V_NET_TRIAND;
   case tTRIOR:   return V_NET_TRIOR;
   case tTRIREG:  return V_NET_TRIREG;
   case tTRI0:    return V_NET_TRI0;
   case tTRI1:    return V_NET_TRI1;
   case tUWIRE:   return V_NET_UWIRE;
   case tWAND:    return V_NET_WAND;
   case tWOR:     return V_NET_WOR;
   case tWIRE:
   default:       return V_NET_WIRE;
   }
}

static vlog_node_t p_net_decl_assignment(vlog_net_kind_t kind,
                                         vlog_node_t datatype,
                                         vlog_node_t *value)
{
   // net_identifier { unpacked_dimension } [ = expression ]

   BEGIN("net declaration assignment");

   vlog_node_t v = vlog_new(V_NET_DECL);
   vlog_set_subkind(v, kind);
   vlog_set_type(v, datatype);
   vlog_set_ident(v, p_identifier());

   while (peek() == tLSQUARE)
      vlog_add_range(v, p_unpacked_dimension());

   add_type_dimensions(v, datatype);

   if (optional(tEQ)) {
      vlog_node_t e = p_pattern_or_expression(v);
      check_concat_sizes(v, e);
      if (value != NULL)
         *value = e;
      else
         vlog_set_value(v, e);
   }

   vlog_set_loc(v, CURRENT_LOC);
   vlog_symtab_put(symtab, v);
   return v;
}

static void p_list_of_net_decl_assignments(vlog_node_t mod,
                                           vlog_net_kind_t kind,
                                           vlog_node_t datatype,
                                           vlog_node_t delay,
                                           vlog_node_t strength,
                                           vlog_strength_t charge)
{
   // net_decl_assignment { , net_decl_assignment }

   BEGIN("list of net declaration assignments");

   do {
      // A value with a delay or strength is assigned separately
      const bool separate = delay != NULL || strength != NULL;
      vlog_node_t value = NULL;

      vlog_node_t v = p_net_decl_assignment(kind, datatype,
                                            separate ? &value : NULL);
      vlog_add_decl(mod, v);

      if (kind == V_NET_TRIREG)
         add_charge(mod, v, charge);

      if (!separate)
         continue;
      else if (value == NULL) {
         if (delay != NULL)
            warn_at(vlog_loc(v), "sorry, the delay of net %pQ is ignored as "
                    "it is not assigned in its declaration", vlog_ident(v));
         continue;
      }

      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_ident(ref, vlog_ident(v));
      vlog_set_ref(ref, v);
      vlog_set_loc(ref, vlog_loc(v));

      vlog_node_t a = vlog_new(V_ASSIGN);
      vlog_set_ident(a, default_label("assign"));
      vlog_set_target(a, ref);
      vlog_set_value(a, value);
      vlog_set_delay(a, delay);
      vlog_set_loc(a, vlog_loc(v));
      if (strength != NULL)
         vlog_add_param(a, strength);

      vlog_add_stmt(mod, a);
   } while (optional(tCOMMA));
}

static vlog_node_t p_drive_strength(void)
{
   //( strength0 , strength1 ) | ( strength1 , strength0 )
   //| ( strength0 , highz1 )  | ( strength1 , highz0 )
   //| ( highz0 , strength1 )  | ( highz1 , strength0 )

   BEGIN("drive strength");

   consume(tLPAREN);

   vlog_strength_t s0, s1;
   switch (peek()) {
   case tSUPPLY0:
   case tSTRONG0:
   case tPULL0:
   case tWEAK0:
      {
         s0 = p_strength0();
         consume(tCOMMA);
         if (optional(tHIGHZ1))
            s1 = V_STRENGTH_HIGHZ;
         else
            s1 = p_strength1();
      }
      break;
   case tHIGHZ0:
      {
         s0 = V_STRENGTH_HIGHZ;
         consume(tHIGHZ0);
         consume(tCOMMA);
         s1 = p_strength1();
      }
      break;
   case tSUPPLY1:
   case tSTRONG1:
   case tPULL1:
   case tWEAK1:
      {
         s1 = p_strength1();
         consume(tCOMMA);
         if (optional(tHIGHZ0))
            s0 = V_STRENGTH_HIGHZ;
         else
            s0 = p_strength0();
      }
      break;
   case tHIGHZ1:
      {
         s1 = V_STRENGTH_HIGHZ;
         consume(tHIGHZ1);
         consume(tCOMMA);
         s0 = p_strength0();
      }
      break;
   default:
      expect(tSUPPLY0, tSTRONG0, tPULL0, tWEAK0, tHIGHZ0, tSUPPLY1, tSTRONG1,
             tPULL1, tWEAK1, tHIGHZ1);
      s0 = s1 = V_STRENGTH_STRONG;
      break;
   }

   consume(tRPAREN);

   vlog_node_t v = vlog_new(V_STRENGTH);
   vlog_set_subkind(v, MAKE_STRENGTH(s0, s1));
   vlog_set_loc(v, CURRENT_LOC);

   return v;
}

static vlog_strength_t p_charge_strength(void)
{
   // ( small ) | ( medium ) | ( large )

   BEGIN("drive charge");

   consume(tLPAREN);

   vlog_strength_t s;
   switch (one_of(tSMALL, tMEDIUM, tLARGE)) {
   default:
   case tSMALL:  s = V_STRENGTH_SMALL;  break;
   case tMEDIUM: s = V_STRENGTH_MEDIUM; break;
   case tLARGE:  s = V_STRENGTH_LARGE;  break;
   }

   consume(tRPAREN);

   return s;
}

static void p_net_declaration(vlog_node_t mod)
{
   // net_type [ drive_strength | charge_strength ] [ vectored | scalared ]
   //     data_type_or_implicit [ delay3 ] list_of_net_decl_assignments ;
   //  | net_type_identifier [ delay_control ] list_of_net_decl_assignments ;
   //  | interconnect implicit_data_type [ # delay_value ] net_identifier
   //     { unpacked_dimension } [ , net_identifier { unpacked_dimension } ] ;

   BEGIN("net declaration");

   ident_t id;
   vlog_node_t dt;
   vlog_net_kind_t kind = V_NET_WIRE;

   switch (peek()) {
   case tINTERCONNECT:
      {
         consume(tINTERCONNECT);

         dt = p_implicit_data_type();

         if (optional(tHASH))
            p_delay_value();

         do {
            id = p_identifier();
            if (peek() == tLSQUARE)
               p_unpacked_dimension();
         } while (optional(tCOMMA));
      }
      break;

   case tID:
      {
         id = p_identifier();
         dt = vlog_symtab_query(symtab, id);
         if (dt == NULL)
            should_not_reach_here();
         // TODO check that the identifier is actually
         // a user declared nettype

         vlog_node_t delay = NULL;
         if (peek() == tHASH)
            delay = p_delay_control();

         p_list_of_net_decl_assignments(mod, kind, dt, delay, NULL,
                                        V_STRENGTH_MEDIUM);
      }
      break;

   default:
      {
         kind = p_net_type();

         vlog_node_t strength = NULL, delay = NULL;
         vlog_strength_t charge = V_STRENGTH_MEDIUM;

         if (peek() == tLPAREN) {
            switch (peek_nth(2)) {
            case tHIGHZ0:
            case tHIGHZ1:
            case tSUPPLY0:
            case tSUPPLY1:
            case tSTRONG0:
            case tSTRONG1:
            case tPULL0:
            case tPULL1:
            case tWEAK0:
            case tWEAK1:
               strength = p_drive_strength();
               break;
            case tSMALL:
            case tMEDIUM:
            case tLARGE:
               if (kind != V_NET_TRIREG)
                  parse_error(&state.last_loc, "charge strength only allowed "
                              "with the trireg keyword");
               charge = p_charge_strength();
               break;
            default:
               one_of(tHIGHZ0, tHIGHZ1, tSUPPLY0, tSUPPLY1, tSTRONG0, tSTRONG1,
                     tPULL0, tPULL1, tWEAK0, tWEAK1, tSMALL, tMEDIUM, tLARGE);
               drop_tokens_until(&state, tSEMI);
               return;
            }
         }

         bool need_packed = false;
         if (optional(tVECTORED) || optional(tSCALARED))
            need_packed = true;

         if (peek() == tID && peek_nth(peek_scope() + 2) == tHASH)
            dt = p_data_type();   // Delay follows the type
         else
            dt = p_data_type_or_implicit();

         if (need_packed) {
            bool has_packed = false;
            unsigned ranges = vlog_ranges(dt);
            for (unsigned i = 0; i < ranges; i++) {
               vlog_node_t r = vlog_range(dt, i);
               if (vlog_subkind(r) == V_DIM_PACKED)
                  has_packed |= true;
            }
            if (!has_packed)
               parse_error(&state.last_loc, "vectored and scalared keywords "
                           "are only allowed with at least a packed dimension");
         }

         if (peek() == tHASH)
            delay = p_delay3();

         p_list_of_net_decl_assignments(mod, kind, dt, delay, strength,
                                        charge);
      }
   }

   consume(tSEMI);
}

static vlog_node_t p_unsized_dimension(void)
{
   // [ ]

   BEGIN("unsized dimension");

   consume(tLSQUARE);
   consume(tRSQUARE);

   vlog_node_t v = vlog_new(V_DIMENSION);
   vlog_set_subkind(v, V_DIM_UNSIZED);
   vlog_set_loc(v, CURRENT_LOC);

   return v;
}

static vlog_node_t p_queue_dimension(void)
{
   // [ $ [ : constant_expression ] ]

   BEGIN("queue dimension");

   consume(tLSQUARE);
   consume(tDOLLAR);

   vlog_node_t v = vlog_new(V_DIMENSION);
   vlog_set_subkind(v, V_DIM_QUEUE);

   if (optional(tCOLON)) {
      vlog_node_t max = p_constant_expression();
      vlog_set_left(v, max);
      vlog_set_right(v, max);
   }

   consume(tRSQUARE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool scan_associative_dimension(void)
{
   // True if there is a data type or an asterisk between the brackets

   switch (peek_nth(2)) {
   case tTIMES:
      return peek_nth(3) == tRSQUARE;
   case tSTRUCT:
   case tUNION:
   case tENUM:
      return true;
   case tSTRINGK:
   case tSVINT:
   case tINTEGER:
   case tBIT:
   case tLOGIC:
   case tREG:
   case tBYTE:
   case tSHORTINT:
   case tLONGINT:
   case tTIME:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
      return peek_nth(3) != tTICK;   // Not a cast
   case tID:
      break;
   default:
      return false;
   }

   vlog_node_t d;
   if (peek_nth(3) != tSCOPE)
      d = vlog_symtab_query(symtab, peek_ident(2));
   else if (peek_nth(4) != tID)
      return false;
   else if (is_unit_prefix(peek_ident(2)))
      d = vlog_symtab_query_unit(symtab, peek_ident(4));
   else {
      vlog_node_t pack = find_package(peek_ident(2));
      if (pack == NULL)
         return false;

      d = vlog_symtab_query_package(symtab, pack, peek_ident(4));
   }

   return d != NULL && is_data_type(d)
      && peek_nth(peek_nth(3) == tSCOPE ? 5 : 3) != tTICK;
}

static vlog_node_t p_associative_dimension(void)
{
   // [ data_type ] | [ * ]

   BEGIN("associative dimension");

   consume(tLSQUARE);

   vlog_node_t v = vlog_new(V_DIMENSION);
   vlog_set_subkind(v, V_DIM_ASSOC);

   if (!optional(tTIMES)) {
      vlog_node_t type = p_data_type();
      if (!vlog_is_key_type(type)) {
         parse_error(&state.last_loc, "sorry, associative arrays with an "
                     "index of this type are not supported");
         type = logic_type();
      }

      vlog_set_type(v, type);
   }

   consume(tRSQUARE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_variable_dimension(void)
{
   // unsized_dimension | unpacked_dimension | associative_dimension
   //   | queue_dimension

   BEGIN("variable dimension");

   switch (peek_nth(2)) {
   case tRSQUARE:
      return p_unsized_dimension();
   case tDOLLAR:
      return p_queue_dimension();
   default:
      if (scan_associative_dimension())
         return p_associative_dimension();
      else
         return p_unpacked_dimension();
   }
}

static vlog_node_t p_variable_decl_assignment(vlog_node_t datatype,
                                              vlog_kind_t kind,
                                              bool is_member)
{
   // variable_identifier { variable_dimension } [ = expression ]
   //   | dynamic_array_variable_identifier unsized_dimension
   //       { variable_dimension } [ = dynamic_array_new ]
   //   | class_variable_identifier [ = class_new ]

   BEGIN("variable declaration assignment");

   vlog_node_t v = vlog_new(kind);
   vlog_set_ident(v, p_identifier());
   vlog_set_type(v, datatype);

   while (peek() == tLSQUARE)
      vlog_add_range(v, p_variable_dimension());

   if (is_member) {
      // The dimensions of a member are part of its type
      vlog_node_t d = vlog_new(kind);
      vlog_set_ident(d, vlog_ident(v));
      vlog_set_type(d, datatype);
      vlog_set_loc(d, CURRENT_LOC);
      vlog_add_type_dimensions(d, v);
      v = d;
   }
   else
      add_type_dimensions(v, datatype);

   bool declared = false;
   if (optional(tEQ)) {
      declared = declare_before_value(v);

      if (peek() == tNEW && peek_nth(2) == tLSQUARE)
         vlog_set_value(v, p_dynamic_array_new(vlog_value_type(v)));
      else if (peek() == tNEW)
         vlog_set_value(v, p_class_new(vlog_get_type(v)));
      else
         vlog_set_value(v, p_pattern_or_expression(v));

      if (vlog_has_value(v))
         vlog_symtab_initial_value(symtab, vlog_value(v));
   }

   vlog_set_loc(v, CURRENT_LOC);

   if (!declared)
      vlog_symtab_put(symtab, v);

   return v;
}

static void p_list_of_variable_decl_assignments(vlog_node_t parent,
                                                vlog_node_t datatype,
                                                vlog_kind_t kind)
{
   // variable_decl_assignment { , variable_decl_assignment }

   BEGIN("list of variable declaration assignments");

   do {
      vlog_add_decl(parent, p_variable_decl_assignment(datatype, kind, false));
   } while (optional(tCOMMA));
}

static bool scan_interface_type(void)
{
   // True if the next tokens are the name of a type in an interface

   if (peek() != tID)
      return false;
   else if (peek_nth(2) == tDOT)
      return true;
   else if (peek_nth(2) != tLSQUARE)
      return false;

   return is_instance(vlog_symtab_query(symtab, peek_ident(1)));
}

static bool is_module_level(vlog_node_t v)
{
   // True for an interface port or an instance outside of generate blocks

   if (vlog_kind(v) == V_INTERFACE_PORT)
      return true;

   const int nstmts = vlog_stmts(module_node);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(module_node, i);
      if (vlog_kind(s) != V_INST_LIST)
         continue;

      const int ninsts = vlog_stmts(s);
      for (int j = 0; j < ninsts; j++) {
         if (vlog_stmt(s, j) == v)
            return true;
      }
   }

   return false;
}

static vlog_node_t nested_interface(vlog_node_t iface, ident_t id)
{
   // The declaration of an interface instantiated in another one if it was
   // analysed before.  Returns NULL if this is not known.

   const int nstmts = vlog_stmts(iface);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(iface, i);
      if (vlog_kind(s) != V_INST_LIST)
         continue;

      const int ninsts = vlog_stmts(s);
      for (int j = 0; j < ninsts; j++) {
         if (vlog_ident(vlog_stmt(s, j)) == id)
            return find_unit(vlog_ident(s), true);
      }
   }

   return interface_of(interface_member(iface, id));
}

static vlog_node_t p_interface_type(void)
{
   // interface_instance_identifier constant_bit_select . type_identifier
   //
   // The interface can also be in another one.  The result is the path to
   // the type which is only found during elaboration.

   BEGIN("interface type");

   vlog_node_t path = NULL, iface = NULL, first = NULL;
   for (;;) {
      ident_t id = p_identifier();

      vlog_node_t mr = vlog_new(V_MOD_REF);
      vlog_set_ident(mr, id);

      vlog_node_t d = NULL;
      if (path != NULL) {
         vlog_set_value(mr, path);

         if (iface != NULL)
            d = interface_member(iface, id);
      }
      else
         d = first = vlog_symtab_query(symtab, id);

      const bool is_last = peek() != tDOT && peek() != tLSQUARE;

      if (path == NULL && !is_instance(d)) {
         parse_error(&state.last_loc, "%pQ is not an instance of an interface "
                     "or an interface port", id);
         first = NULL;
      }
      else if (iface != NULL && is_last && (d == NULL || !is_data_type(d))) {
         diag_t *e = diag_new(DIAG_ERROR, &state.last_loc);
         diag_printf(e, "interface %pQ has no type named %pQ",
                     vlog_ident2(iface), id);
         diag_hint(e, vlog_loc(iface), "interface declared here");
         diag_emit(e);
         first = NULL;
      }
      else if (iface != NULL && !is_last && d != NULL && !is_instance(d)) {
         parse_error(&state.last_loc, "%pQ is not an interface in interface "
                     "%pQ", id, vlog_ident2(iface));
         first = NULL;
      }

      if (optional(tLSQUARE)) {
         vlog_add_param(mr, p_constant_expression());
         consume(tRSQUARE);
      }

      vlog_set_loc(mr, CURRENT_LOC);
      path = mr;

      if (is_last)
         break;

      iface = iface != NULL ? nested_interface(iface, id) : interface_of(d);

      consume(tDOT);
   }

   if (first == NULL)
      return NULL;
   else if (module_node == NULL || (vlog_flags(module_node) & VLOG_F_NESTED)) {
      parse_error(CURRENT_LOC, "sorry, a type from an interface cannot be "
                  "used in a nested module");
      return NULL;
   }
   else if (!is_module_level(first)) {
      parse_error(CURRENT_LOC, "sorry, a type cannot be taken from an "
                  "interface which is declared in a generate block");
      return NULL;
   }

   return path;
}

static void p_interface_typedef(vlog_node_t v)
{
   // Sets the type of a declaration before its name is known

   vlog_node_t path = p_interface_type();
   vlog_set_type(v, implicit_type());
   vlog_set_flags(v, VLOG_F_TYPE_PARAM);

   // Without a value this only suppresses other errors
   if (path != NULL)
      vlog_set_value(v, path);
}

static vlog_node_t hoist_interface_type(vlog_node_t v)
{
   // The types of a module are all found before the rest of it is elaborated
   // so the one in a block is the name of another in the module

   if (!vlog_has_value(v))
      return v;

   vlog_set_ident(v, unique_name(istr(vlog_ident(v)), vlog_loc(v)));
   vlog_add_decl(module_node, v);

   vlog_node_t alias = vlog_new(V_TYPE_DECL);
   vlog_set_loc(alias, vlog_loc(v));
   vlog_set_type(alias, v);
   return alias;
}

static vlog_node_t p_type_declaration(vlog_node_t parent)
{
   // typedef data_type type_identifier { variable_dimension } ;
   //   | typedef interface_instance_identifier constant_bit_select .
   //       type_identifier type_identifier ;
   //   | typedef [ enum | struct | union | class | interface class ]
   //       type_identifier ;

   BEGIN("type declaration");

   consume(tTYPEDEF);

   // A forward declaration has no effect as the type cannot be used
   // before the full declaration
   const bool has_kind = scan(tENUM, tSTRUCT, tUNION, tCLASS);
   if (peek_nth(has_kind + 1) == tID && peek_nth(has_kind + 2) == tSEMI) {
      bool is_forward = false;
      if (has_kind)
         is_forward = one_of(tENUM, tSTRUCT, tUNION, tCLASS) == tCLASS;

      ident_t id = p_identifier();
      if (is_forward)
         declare_forward_class(id);

      consume(tSEMI);
      return NULL;
   }

   vlog_node_t v = vlog_new(V_TYPE_DECL);
   const bool is_iface = scan_interface_type();
   if (is_iface)
      p_interface_typedef(v);
   else
      vlog_set_type(v, p_data_type());

   ident_t id = p_identifier();
   vlog_set_ident(v, id);

   if (is_iface && (parent != module_node || peek() == tLSQUARE)) {
      vlog_set_loc(v, CURRENT_LOC);
      v = hoist_interface_type(v);
      vlog_set_ident(v, id);
   }

   while (peek() == tLSQUARE)
      vlog_add_range(v, p_variable_dimension());

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   vlog_symtab_put(symtab, v);
   return v;
}

static vlog_node_t p_package_import_item(void)
{
   // package_identifier :: identifier | package_identifier :: *

   BEGIN("package import item");

   vlog_node_t pack = p_package_identifier();

   vlog_node_t v = vlog_new(V_IMPORT_DECL);
   if (pack != NULL)
      vlog_set_ref(v, pack);

   consume(tSCOPE);

   if (peek() == tID)
      vlog_set_ident(v, p_identifier());
   else
      one_of(tTIMES, tID);

   vlog_set_loc(v, CURRENT_LOC);
   vlog_symtab_import(symtab, v);
   return v;
}

static void check_export(vlog_node_t parent, vlog_node_t pack, ident_t id)
{
   // See 1800-2023 section 26.6

   bool imported = false;
   const int ndecls = vlog_decls(parent);
   for (int i = 0; i < ndecls && !imported; i++) {
      vlog_node_t d = vlog_decl(parent, i);
      if (vlog_kind(d) == V_IMPORT_DECL && vlog_has_ref(d)
          && vlog_ref(d) == pack)
         imported = !vlog_has_ident(d) || vlog_ident(d) == id;
   }

   if (!imported)
      rule_at(&state.last_loc, "%pQ is exported but was not imported from "
              "package %pQ", id, vlog_ident2(pack));
}

static void p_package_export_declaration(vlog_node_t parent)
{
   // export *::* ;
   //   | export package_import_item { , package_import_item } ;

   BEGIN("package export declaration");

   consume(tEXPORT);

   do {
      vlog_node_t v = vlog_new(V_EXPORT_DECL);

      if (optional(tTIMES)) {
         consume(tSCOPE);
         consume(tTIMES);
      }
      else {
         vlog_node_t pack = p_package_identifier();
         if (pack != NULL)
            vlog_set_ref(v, pack);

         consume(tSCOPE);

         if (peek() == tID) {
            ident_t id = p_identifier();
            vlog_set_ident(v, id);

            if (pack != NULL
                && vlog_symtab_query_package(symtab, pack, id) == NULL)
               parse_error(&state.last_loc, "package %pQ does not contain a "
                           "declaration of %pQ", vlog_ident2(pack), id);
            else if (pack != NULL)
               check_export(parent, pack, id);
         }
         else
            one_of(tTIMES, tID);
      }

      vlog_set_loc(v, CURRENT_LOC);
      vlog_add_decl(parent, v);
   } while (optional(tCOMMA));

   consume(tSEMI);
}

static void p_package_import_declaration(vlog_node_t parent)
{
   // import package_import_item { , package_import_item } ;

   BEGIN("package import declaration");

   consume(tIMPORT);

   do {
      vlog_add_decl(parent, p_package_import_item());
   } while (optional(tCOMMA));

   consume(tSEMI);
}

static void check_static_init_cb(vlog_node_t v, void *context)
{
   if (vlog_kind(v) != V_REF || !vlog_has_ref(v))
      return;

   switch (vlog_kind(vlog_ref(v))) {
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
      parse_error(vlog_loc(v), "initial value of static variable cannot "
                  "reference automatic variable %pQ", vlog_ident(v));
      break;
   default:
      break;
   }
}

static void p_list_of_static_decl_assignments(vlog_node_t parent,
                                              vlog_node_t dt,
                                              vlog_flags_t flags)
{
   // variable_decl_assignment { , variable_decl_assignment }

   EXTEND("list of variable declaration assignments");

   // The variable keeps its value between executions of the subroutine or
   // block so is stored in the enclosing module
   vlog_node_t scope = vlog_symtab_static_scope(symtab) ?: unit_node;
   assert(scope != NULL);

   if (vlog_symtab_in_package(symtab))
      flags |= VLOG_F_PACKAGE;

   do {
      vlog_node_t v = p_variable_decl_assignment(dt, V_VAR_DECL, false);
      vlog_set_flags(v, flags);

      if (vlog_has_value(v))
         vlog_visit(vlog_value(v), check_static_init_cb, NULL);

      // Must not conflict with other names in the module
      vlog_set_ident(v, unique_name(istr(vlog_ident(v)), vlog_loc(v)));

      vlog_add_decl(scope, v);

      // Also left here for hierarchical names and constant functions
      if (vlog_kind(parent) == V_SEQ_BLOCK || vlog_kind(parent) == V_FORK
          || vlog_kind(parent) == V_TASK_DECL
          || vlog_kind(parent) == V_FUNC_DECL)
         vlog_add_decl(parent, v);
   } while (optional(tCOMMA));
}

static void p_data_declaration(vlog_node_t parent, vlog_kind_t kind)
{
   // [ const ] [ var ] [ lifetime ] data_type_or_implicit
   //     list_of_variable_decl_assignments ;
   //  | type_declaration | package_import_declaration | net_type_declaration

   BEGIN("data declaration");

   switch (peek()) {
   case tTYPEDEF:
      {
         vlog_node_t v = p_type_declaration(parent);
         if (v != NULL)
            vlog_add_decl(parent, v);
      }
      break;
   case tIMPORT:
      if (peek_nth(2) == tSTRING) {
         vlog_node_t v = p_dpi_import(kind == V_VAR_DECL);
         if (v != NULL)
            vlog_add_decl(parent, v);
      }
      else
         p_package_import_declaration(parent);
      break;
   default:
      {
         vlog_flags_t flags = kind == V_LOCAL_DECL ? lifetime : 0;
         bool is_static = false, is_automatic = false;

         if (kind == V_VAR_DECL && vlog_symtab_in_package(symtab))
            flags |= VLOG_F_PACKAGE;

         if (optional(tCONST))
            flags |= VLOG_F_CONST;

         optional(tVAR);

         if (scan(tSTATIC, tAUTOMATIC)) {
            flags &= ~VLOG_F_AUTOMATIC;
            flags |= p_lifetime();

            is_automatic = flags & VLOG_F_AUTOMATIC;
            is_static = !is_automatic;

            if (kind == V_VAR_DECL && !is_static)
               parse_error(&state.last_loc, "automatic variables cannot be "
                           "declared outside a procedural block");
         }

         const int first = vlog_decls(parent);

         vlog_node_t dt = p_data_type_or_implicit();

         if (kind == V_LOCAL_DECL && vlog_kind(dt) == V_DATA_TYPE
             && vlog_subkind(dt) == DT_EVENT) {
            // Stored in the module as processes wait for it
            if (is_automatic)
               parse_error(&state.last_loc, "sorry, automatic variables with "
                           "event type are not supported");
            else if (flags & VLOG_F_AUTOMATIC)
               warn_at(&state.last_loc, "sorry, this named event is shared by "
                       "all the concurrent calls of the subroutine");

            flags &= ~VLOG_F_AUTOMATIC;
            is_static = true;
         }

         if (is_static && kind == V_LOCAL_DECL)
            p_list_of_static_decl_assignments(parent, dt, flags);
         else {
            p_list_of_variable_decl_assignments(parent, dt, kind);

            const int ndecls = vlog_decls(parent);
            for (int i = first; i < ndecls; i++) {
               vlog_node_t d = vlog_decl(parent, i);
               if (vlog_kind(d) == kind)
                  vlog_set_flags(d, flags);
            }
         }

         consume(tSEMI);
      }
   }
}

static v_port_kind_t p_port_direction(void)
{
   // input | output | inout | ref

   BEGIN("port direction");

   switch (one_of(tINPUT, tOUTPUT, tINOUT)) {
   case tINPUT:  return V_PORT_INPUT;
   case tOUTPUT: return V_PORT_OUTPUT;
   case tINOUT:  return V_PORT_INOUT;
   default:      return V_PORT_INPUT;
   }
}

static v_port_kind_t p_tf_port_direction(void)
{
   // port_direction | const ref

   BEGIN("task or function port direction");

   switch (peek()) {
   case tCONST:
      consume(tCONST);
      consume(tREF);
      return V_PORT_CONST_REF;
   case tREF:
      consume(tREF);
      return V_PORT_REF;
   default:
      return p_port_direction();
   }
}

static void p_tf_port_dimensions(vlog_node_t port)
{
   // { variable_dimension }

   if (peek() != tLSQUARE && !vlog_has_unpacked_dims(vlog_type(port)))
      return;

   vlog_node_t dims = vlog_new(V_TF_PORT_DECL);
   vlog_set_loc(dims, &state.last_loc);

   while (peek() == tLSQUARE)
      vlog_add_range(dims, p_variable_dimension());

   vlog_add_type_dimensions(port, dims);
   check_array_elements(vlog_type(port), "arguments");
}

static bool scan_unnamed_type(void)
{
   // True if the next tokens are the name of a type that is not followed
   // by the name of the argument

   if (peek() != tID)
      return false;

   switch (peek_nth(peek_scope() + 2)) {
   case tCOMMA:
   case tRPAREN:
      {
         vlog_node_t dt = peek_reference();
         return dt != NULL && is_data_type(dt);
      }
   default:
      return false;
   }
}

static void default_argument_cb(vlog_node_t v, void *context)
{
   // The object of the call can be used
   if (vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_TF_PORT_DECL
       && !icmp(vlog_ident(v), "this") && !icmp(vlog_ident(v), "super")) {
      parse_error(vlog_loc(v), "argument %pQ cannot be used in the default "
                  "value of another argument", vlog_ident(v));
      vlog_set_ref(v, NULL);
   }
}

static void p_tf_port_default(vlog_node_t port)
{
   // The value belongs to the scope that contains the declaration of the
   // subroutine: see 1800-2023 section 13.5.3

   vlog_node_t value = p_pattern_or_expression(port);
   vlog_visit_only(value, default_argument_cb, NULL, V_REF);
   vlog_set_value(port, value);
}

static vlog_node_t p_tf_port_item(v_port_kind_t *kind, vlog_node_t *dt,
                                  bool foreign)
{
   // { attribute_instance } [ tf_port_direction ] [ var ]
   //    data_type_or_implicit [ port_identifier { variable_dimension }
   //    [ = expression ] ]

   BEGIN("task or function port item");

   vlog_node_t v = vlog_new(V_TF_PORT_DECL);

   skip_over_attributes();

   if (scan(tINPUT, tOUTPUT, tINOUT, tREF, tCONST)) {
      *kind = p_tf_port_direction();
      optional(tVAR);
      *dt = foreign && scan_unnamed_type()
         ? p_data_type() : p_data_type_or_implicit();
   }
   else if (foreign && scan_unnamed_type())
      *dt = p_data_type();
   else if (optional(tVAR) || peek() != tID || scan_type_identifier())
      *dt = p_data_type_or_implicit();
   else if (*dt == NULL)
      *dt = p_implicit_data_type();

   vlog_set_subkind(v, *kind);
   vlog_set_type(v, *dt);

   if (peek() == tID) {
      vlog_set_ident(v, p_identifier());

      p_tf_port_dimensions(v);

      if (optional(tEQ))
         p_tf_port_default(v);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_tf_port_list(vlog_node_t tf)
{
   // tf_port_item { , tf_port_item }

   BEGIN("task or function port list");

   // The arguments of an imported function may not have a name
   const bool foreign = vlog_dpi_call(tf) != NULL;

   v_port_kind_t kind = V_PORT_INPUT;
   vlog_node_t dt = NULL;
   do {
      vlog_node_t v = p_tf_port_item(&kind, &dt, foreign);
      vlog_add_port(tf, v);

      if (vlog_has_ident(v))  // Ignore unnamed ports
         vlog_symtab_put(symtab, v);
   } while (optional(tCOMMA));
}

static void name_tf_ports(vlog_node_t tf)
{
   // Only the arguments of a prototype may not have a name but this is
   // not an error as other tools accept it

   if (vlog_dpi_call(tf) != NULL)
      return;

   const int nports = vlog_ports(tf);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(tf, i);
      if (!vlog_has_ident(p))
         vlog_set_ident(p, ident_sprintf("unnamed$%d", i + 1));
   }
}

static void p_list_of_tf_variable_identifiers(vlog_node_t tf,
                                              v_port_kind_t kind,
                                              vlog_node_t dt)
{
   // port_identifier { variable_dimension } [ = expression ]
   //    { , port_identifier { variable_dimension } [ = expression ] }

   BEGIN("list of task or function variable identifiers");

   do {
      vlog_node_t v = vlog_new(V_TF_PORT_DECL);
      vlog_set_subkind(v, kind);
      vlog_set_type(v, dt);
      vlog_set_ident(v, p_identifier());
      vlog_set_loc(v, &state.last_loc);

      p_tf_port_dimensions(v);

      if (optional(tEQ))
         p_tf_port_default(v);

      vlog_add_port(tf, v);
      vlog_symtab_put(symtab, v);
   } while (optional(tCOMMA));
}

static void p_tf_port_declaration(vlog_node_t tf)
{
   // { attribute_instance } tf_port_direction [ var ] data_type_or_implicit
   //    list_of_tf_variable_identifiers ;

   BEGIN("task or function port declaration");

   v_port_kind_t kind = p_tf_port_direction();

   optional(tVAR);

   vlog_node_t dt = p_data_type_or_implicit();

   p_list_of_tf_variable_identifiers(tf, kind, dt);

   consume(tSEMI);
}

static void p_tf_item_declaration(vlog_node_t tf)
{
   // block_item_declaration | tf_port_declaration

   BEGIN("task or function item declaration");

   switch (peek()) {
   case tINPUT:
   case tOUTPUT:
   case tINOUT:
   case tREF:
      p_tf_port_declaration(tf);
      break;
   case tCONST:
      if (peek_nth(2) == tREF)
         p_tf_port_declaration(tf);
      else
         p_block_item_declaration(tf);
      break;
   default:
      p_block_item_declaration(tf);
      break;
   }
}

static void p_task_body_declaration(vlog_node_t task)
{
   // [ interface_identifier . | class_scope ] task_identifier ;
   //    { tf_item_declaration } { statement_or_null }
   //    endtask [ : task_identifier ]
   // | [ interface_identifier . | class_scope ] task_identifier
   //    ( [ tf_port_list ] ) ; { block_item_declaration }
   //    { statement_or_null } endtask [ : task_identifier ]

   BEGIN("task body declaration");

   if (scan_extern_body()) {
      p_extern_body(true, NULL);
      return;
   }

   ident_t id = p_identifier();
   vlog_set_ident(task, id);
   vlog_set_ident2(task, vlog_symtab_qualified(symtab) ?: unit_scope());
   vlog_set_loc(task, &state.last_loc);

   vlog_symtab_put(symtab, task);

   vlog_symtab_push(symtab, task);

   const vlog_kind_t old_param_kind = param_kind;
   param_kind = V_LOCALPARAM;

   if (optional(tLPAREN)) {
      if (peek() != tRPAREN) {
         p_tf_port_list(task);
         name_tf_ports(task);
      }
      consume(tRPAREN);

      consume(tSEMI);

      skip_over_attributes();

      while (scan_block_item_declaration()) {
         p_block_item_declaration(task);
         skip_over_attributes();
      }
   }
   else {
      consume(tSEMI);

      skip_over_attributes();

      while (scan_tf_item_declaration()) {
         p_tf_item_declaration(task);
         skip_over_attributes();
      }
   }

   while (not_at_token(tENDTASK)) {
      vlog_node_t s = p_statement_or_null();
      if (s != NULL)
         vlog_add_stmt(task, s);
   }

   consume(tENDTASK);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (id != name)
         error_at(&state.last_loc, "'%s' does not match task name '%s'",
                  istr(name), istr(id));
   }

   vlog_symtab_pop(symtab);
   param_kind = old_param_kind;
}

static vlog_flags_t p_lifetime(void)
{
   // static | automatic

   BEGIN("lifetime");

   switch (one_of(tSTATIC, tAUTOMATIC)) {
   case tAUTOMATIC: return VLOG_F_AUTOMATIC;
   default:         return 0;
   }
}

static vlog_node_t p_task_declaration(void)
{
   // task [ dynamic_override_specifiers ] [ lifetime ] task_body_declaration

   BEGIN("task declaration");

   vlog_node_t v = vlog_new(V_TASK_DECL);
   if (vlog_symtab_in_package(symtab))
      vlog_set_flags(v, VLOG_F_PACKAGE);

   consume(tTASK);

   const vlog_flags_t save_lifetime = lifetime;
   if (scan(tSTATIC, tAUTOMATIC))
      lifetime = p_lifetime();

   vlog_set_flags(v, lifetime);

   p_task_body_declaration(v);

   lifetime = save_lifetime;

   if (!vlog_has_ident(v))
      return NULL;   // Body of a method declared in a class

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_function_data_type_or_implicit(void)
{
   // data_type_or_void | implicit_data_type

   BEGIN("function data type or implicit");

   switch (peek()) {
   case tREG:
   case tSTRUCT:
   case tUNION:
   case tENUM:
   case tSVINT:
   case tINTEGER:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tLOGIC:
   case tBIT:
   case tBYTE:
   case tSHORTINT:
   case tLONGINT:
   case tTIME:
   case tSTRINGK:
   case tCHANDLE:
   case tTYPE:
   case tEVENT:
   case tVIRTUAL:
   case tVOID:
      return p_data_type_or_void();
   case tID:
      {
         vlog_node_t dt = peek_reference();
         if (peek_scope()) {
            switch (peek_nth(peek_scope() + 1)) {
            case tNEW:
               return p_implicit_data_type();
            default:
               break;
            }

            switch (peek_nth(peek_scope() + 2)) {
            case tLPAREN:
            case tSEMI:
               return p_implicit_data_type();
            default:
               return p_data_type();
            }
         }
         else if (peek_nth(2) == tLPAREN || peek_nth(2) == tSEMI)
            return p_implicit_data_type();   // Hides the name of a type
         else if (dt != NULL && is_data_type(dt))
            return p_data_type();
         else
            return p_implicit_data_type();
      }
   default:
      return p_implicit_data_type();
   }
}

static void p_function_body_declaration(vlog_node_t func)
{
   // function_data_type_or_implicit [ interface_identifier . | class_scope ]
   //    function_identifier ; { tf_item_declaration }
   //    { function_statement_or_null } endfunction [ : function_identifier ]
   // | function_data_type_or_implicit [ interface_identifier . | class_scope ]
   //    function_identifier ( [ tf_port_list ] ) ; { block_item_declaration }
   //    { function_statement_or_null } endfunction [ : function_identifier ]

   BEGIN("function body declaration");

   vlog_node_t dt = p_function_data_type_or_implicit();

   if (scan_extern_body()) {
      p_extern_body(false, dt);
      return;
   }

   if (dt != NULL) {   // Otherwise void
      vlog_set_type(func, dt);

      vlog_node_t dims = vlog_new(V_TF_PORT_DECL);
      vlog_set_loc(dims, &state.last_loc);
      vlog_add_type_dimensions(func, dims);
      check_array_elements(vlog_type(func), "the result of a function");
   }

   ident_t id = p_identifier();
   vlog_set_ident(func, id);
   vlog_set_ident2(func, vlog_symtab_qualified(symtab) ?: unit_scope());
   vlog_set_loc(func, &state.last_loc);

   vlog_symtab_put(symtab, func);

   vlog_symtab_push(symtab, func);

   const vlog_kind_t old_param_kind = param_kind;
   param_kind = V_LOCALPARAM;

   if (optional(tLPAREN)) {
      if (peek() != tRPAREN) {
         p_tf_port_list(func);
         name_tf_ports(func);
      }
      consume(tRPAREN);

      consume(tSEMI);

      skip_over_attributes();

      while (scan_block_item_declaration()) {
         p_block_item_declaration(func);
         skip_over_attributes();
      }
   }
   else {
      consume(tSEMI);

      skip_over_attributes();

      while (scan_tf_item_declaration()) {
         p_tf_item_declaration(func);
         skip_over_attributes();
      }
   }

   while (not_at_token(tENDFUNCTION)) {
      vlog_node_t s = p_statement_or_null();
      if (s != NULL)
         vlog_add_stmt(func, s);
   }

   consume(tENDFUNCTION);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (id != name)
         error_at(&state.last_loc, "'%s' does not match function name '%s'",
                  istr(name), istr(id));
   }

   vlog_symtab_pop(symtab);
   param_kind = old_param_kind;
}

static vlog_node_t p_function_declaration(void)
{
   // function [ lifetime ] function_body_declaration

   BEGIN("function declaration");

   vlog_node_t v = vlog_new(V_FUNC_DECL);
   if (vlog_symtab_in_package(symtab))
      vlog_set_flags(v, VLOG_F_PACKAGE);

   consume(tFUNCTION);

   const vlog_flags_t save_lifetime = lifetime;
   if (scan(tSTATIC, tAUTOMATIC))
      lifetime = p_lifetime();

   vlog_set_flags(v, lifetime);

   p_function_body_declaration(v);

   lifetime = save_lifetime;

   if (!vlog_has_ident(v))
      return NULL;   // Body of a method declared in a class

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool p_dpi_spec_string(void)
{
   // "DPI-C" | "DPI"

   BEGIN("DPI specification string");

   if (!consume(tSTRING))
      return false;

   text_buf_t *tb = state.last_lval.text;
   const bool ok = strcmp(tb_get(tb), "DPI-C") == 0;
   if (!ok) {
      diag_t *d = diag_new(DIAG_ERROR, &state.last_loc);
      diag_printf(d, "expected \"DPI-C\" but found \"%s\"", tb_get(tb));
      if (strcmp(tb_get(tb), "DPI") == 0)
         diag_hint(d, &state.last_loc, "sorry, the interface with this name "
                   "is not supported, it has a different representation of "
                   "vectors");
      diag_emit(d);
   }

   tb_free(tb);
   return ok;
}

static ident_t p_dpi_c_identifier(void)
{
   // [ c_identifier = ]

   BEGIN("C identifier");

   ident_t id = p_identifier();
   consume(tEQ);
   return id;
}

static void check_c_identifier(ident_t id, const loc_t *loc)
{
   const char *str = istr(id);
   bool valid = *str != '\0' && !isdigit_iso88591(*str);
   for (const char *p = str; valid && *p != '\0'; p++)
      valid = (*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z')
         || (*p >= 'A' && *p <= 'Z') || *p == '_';

   if (!valid) {
      diag_t *d = diag_new(DIAG_ERROR, loc);
      diag_printf(d, "%pQ cannot be the name of a function in C", id);
      diag_hint(d, loc, "give another one before the prototype as in "
                "\"DPI-C\" c_name = function");
      diag_emit(d);
   }
}

static void check_dpi_port(vlog_node_t port, int nth)
{
   // The arguments of an imported function may not have a name

   if (!vlog_has_ident(port)) {
      vlog_set_ident(port, ident_sprintf("arg%d", nth + 1));
      p_tf_port_dimensions(port);   // From a named type
   }

   if (vlog_is_ref_port(port)) {
      parse_error(vlog_loc(port), "argument %pQ of an imported function "
                  "cannot be passed by reference", vlog_ident(port));
      vlog_set_subkind(port, V_PORT_INPUT);
   }

   // The function writes to the elements of the array given in the call and
   // cannot change its size
   if (vlog_subkind(port) == V_PORT_OUTPUT
       && vlog_has_dynamic_dims(vlog_type(port)))
      vlog_set_subkind(port, V_PORT_INOUT);
}

static vlog_node_t p_dpi_import(bool allowed)
{
   // import dpi_spec_string [ context | pure ] [ c_identifier = ]
   //     function data_type_or_void function_identifier
   //     [ ( [ tf_port_list ] ) ] ;
   //   | import dpi_spec_string [ context ] [ c_identifier = ]
   //     task task_identifier [ ( [ tf_port_list ] ) ] ;

   BEGIN("DPI import declaration");

   consume(tIMPORT);

   if (!p_dpi_spec_string()) {
      drop_tokens_until(&state, tSEMI);
      return NULL;
   }

   if (!allowed)
      parse_error(CURRENT_LOC, "functions cannot be imported here");

   int flags = 0;
   if (peek() == tID && peek_nth(2) != tEQ) {
      if (icmp(peek_ident(1), "context"))
         flags |= V_DPI_CONTEXT;
      else if (icmp(peek_ident(1), "pure"))
         flags |= V_DPI_PURE;

      if (flags != 0)
         consume(tID);
   }

   ident_t cname = NULL;
   if (peek() == tID) {
      cname = p_dpi_c_identifier();
      check_c_identifier(cname, &state.last_loc);
   }

   vlog_node_t v;
   if (peek() == tTASK) {
      consume(tTASK);

      if (flags & V_DPI_PURE)
         parse_error(&state.last_loc, "an imported task cannot be pure");

      v = vlog_new(V_TASK_DECL);
   }
   else {
      if (!consume(tFUNCTION)) {
         drop_tokens_until(&state, tSEMI);
         return NULL;
      }

      v = vlog_new(V_FUNC_DECL);

      vlog_node_t dt = p_function_data_type_or_implicit();
      if (dt != NULL)
         vlog_set_type(v, dt);
   }

   vlog_flags_t vflags = VLOG_F_AUTOMATIC;
   if (vlog_symtab_in_package(symtab))
      vflags |= VLOG_F_PACKAGE;
   vlog_set_flags(v, vflags);

   ident_t id = p_identifier();
   vlog_set_ident(v, id);
   vlog_set_loc(v, &state.last_loc);

   // The block may not have a name if this is not allowed here
   ident_t qual = allowed ? vlog_symtab_qualified(symtab) : NULL;
   vlog_set_ident2(v, qual ?: unit_scope());

   if (cname == NULL) {
      cname = id;
      check_c_identifier(cname, &state.last_loc);
   }

   vlog_node_t call = vlog_new(V_DPI_CALL);
   vlog_set_loc(call, &state.last_loc);
   vlog_set_ident(call, cname);
   vlog_set_ival(call, flags);
   vlog_set_ref(call, v);
   vlog_add_stmt(v, call);

   vlog_symtab_put(symtab, v);
   vlog_symtab_push(symtab, v);

   if (optional(tLPAREN)) {
      if (peek() != tRPAREN)
         p_tf_port_list(v);
      consume(tRPAREN);
   }

   vlog_symtab_pop(symtab);

   const int nports = vlog_ports(v);
   for (int i = 0; i < nports; i++)
      check_dpi_port(vlog_port(v, i), i);

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_dpi_export(void)
{
   // export dpi_spec_string [ c_identifier = ] function function_identifier ;
   //   | export dpi_spec_string [ c_identifier = ] task task_identifier ;

   BEGIN("DPI export declaration");

   consume(tEXPORT);

   if (!p_dpi_spec_string()) {
      drop_tokens_until(&state, tSEMI);
      return;
   }

   if (peek() == tID)
      (void)p_dpi_c_identifier();

   one_of(tFUNCTION, tTASK);
   ident_t id = p_identifier();
   consume(tSEMI);

   // The design can still be simulated without the C code which calls it
   warn_at(CURRENT_LOC, "sorry, %pQ cannot be called from C as the export of "
           "functions and tasks is not supported", id);
}

static vlog_node_t p_constant_param_expression(void)
{
   // mintypmax_expression | data_type | $

   BEGIN("constant parameter expression");

   return p_mintypmax_expression(NULL);
}

static vlog_node_t p_array_param_pattern(vlog_node_t dt, int ndims)
{
   // Assignment pattern for an unpacked array local parameter with one
   // value for each element

   BEGIN("assignment pattern");

   consume(tTICK);
   consume(tLBRACE);

   vlog_node_t v = vlog_new(V_CONCAT);

   do {
      if (peek() == tDEFAULT) {
         consume(tDEFAULT);
         parse_error(&state.last_loc, "sorry, default values for array "
                     "parameters are not supported");
         consume(tCOLON);
      }

      if (ndims > 1 && peek() == tTICK)
         vlog_add_param(v, p_array_param_pattern(dt, ndims - 1));
      else
         vlog_add_param(v, p_pattern_or_expression(dt));

      if (peek() == tCOLON) {
         consume(tCOLON);
         parse_error(&state.last_loc, "sorry, index keys for array "
                     "parameters are not supported");
         (void)p_pattern_or_expression(dt);
      }
   } while (optional(tCOMMA));

   consume(tRBRACE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static bool is_list_param(vlog_node_t v)
{
   // True if the type of an array parameter cannot be used for an assignment
   // pattern

   vlog_node_t dt = vlog_type(v);
   return vlog_is_real(dt) || is_dependent_type(dt)
      || (is_implicit_data_type(dt) && vlog_ranges(dt) == 0);
}

static vlog_node_t p_param_assignment(vlog_node_t datatype, vlog_kind_t kind)
{
   // parameter_identifier { unpacked_dimension }
   //   [ = constant_param_expression ]

   BEGIN("parameter assignment");

   vlog_node_t v = vlog_new(kind);
   vlog_set_ident(v, p_identifier());
   vlog_set_type(v, datatype);

   while (peek() == tLSQUARE)
      vlog_add_range(v, p_unpacked_dimension());

   add_type_dimensions(v, datatype);

   if (optional(tEQ)) {
      if (peek() == tTICK && vlog_ranges(v) > 0 && is_list_param(v))
         vlog_set_value(v, p_array_param_pattern(datatype, vlog_ranges(v)));
      else if (vlog_ranges(v) > 0)
         vlog_set_value(v, p_pattern_or_expression(v));
      else if (!is_implicit_data_type(datatype)
               || (peek() == tTICK && vlog_ranges(datatype) > 0))
         vlog_set_value(v, p_mintypmax_expression(datatype));
      else {
         vlog_node_t value = p_constant_param_expression();
         vlog_set_value(v, value);

         // The type is that of the value, see 1800-2023 section 6.20.2
         if (vlog_ranges(datatype) == 0 && vlog_is_string(value)) {
            vlog_node_t dt = vlog_new(V_DATA_TYPE);
            vlog_set_subkind(dt, DT_STRING);
            vlog_set_loc(dt, vlog_loc(value));
            vlog_set_type(v, dt);
         }
      }
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_list_of_param_assignments(vlog_node_t parent,
                                        vlog_node_t datatype,
                                        vlog_kind_t kind, bool in_header)
{
   // param_assignment { , param_assignment }

   BEGIN("list of parameter assignments");

   do {
      vlog_node_t v = p_param_assignment(datatype, kind);
      vlog_symtab_put(symtab, v);

      // See 1800-2023 section 6.20.1
      if (kind == V_PARAM_DECL && !vlog_has_value(v) && !in_header)
         strict_at(vlog_loc(v), "parameter %pQ which is not in the parameter "
                 "port list should have a default value", vlog_ident(v));

      vlog_add_decl(parent, v);

      // In the header the next name may be the type of another parameter
      if (peek_nth(3) == tID || peek_nth(3) == tSCOPE)
         break;
   } while (peek_nth(2) == tID && optional(tCOMMA));
}

static void p_list_of_type_assignments(vlog_node_t parent, bool is_param)
{
   // type_assignment { , type_assignment }
   //
   // type_assignment ::= type_identifier [ = data_type ]
   //
   // The list can start with [ enum | struct | union | class
   //   | interface class ]

   BEGIN("list of type assignments");

   vlog_flags_t only = 0;
   if (scan(tENUM, tSTRUCT, tUNION, tCLASS) && peek_nth(2) == tID) {
      switch (one_of(tENUM, tSTRUCT, tUNION, tCLASS)) {
      case tENUM:   only = VLOG_F_ONLY_ENUM; break;
      case tSTRUCT: only = VLOG_F_ONLY_STRUCT; break;
      case tUNION:  only = VLOG_F_ONLY_UNION; break;
      case tCLASS:  only = VLOG_F_ONLY_CLASS; break;
      }
   }

   do {
      vlog_node_t v = vlog_new(V_TYPE_DECL);
      vlog_set_ident(v, p_identifier());

      if (is_param)
         vlog_set_flags(v, VLOG_F_TYPE_PARAM);

      vlog_set_flags(v, only);

      if (optional(tEQ)) {
         if (!is_param && scan_interface_type()) {
            // This is a common extension as 1800-2023 section 6.18 only
            // has a typedef
            ident_t id = vlog_ident(v);
            p_interface_typedef(v);

            if (parent != module_node) {
               vlog_set_loc(v, CURRENT_LOC);
               v = hoist_interface_type(v);
               vlog_set_ident(v, id);
            }
         }
         else {
            vlog_node_t dt = p_data_type();
            check_no_unpacked_dims(dt, "parameters");
            vlog_set_type(v, dt);
            vlog_check_type_kind(v, dt, CURRENT_LOC);
         }
      }
      else {
         vlog_set_type(v, implicit_type());   // No default

         if (!is_param)
            parse_error(&state.last_loc, "local parameter must have a value");
      }

      vlog_set_loc(v, CURRENT_LOC);
      vlog_symtab_put(symtab, v);
      vlog_add_decl(parent, v);
   } while (peek_nth(2) == tID && peek_nth(3) != tID && optional(tCOMMA));
}

static void p_parameter_declaration(vlog_node_t mod, bool in_header)
{
   // parameter data_type_or_implicit list_of_param_assignments
   //   | parameter type list_of_type_assignments

   BEGIN("parameter declaration");

   consume(tPARAMETER);

   if (peek_nth(2) != tLPAREN && optional(tTYPE)) {
      p_list_of_type_assignments(mod, param_kind == V_PARAM_DECL);
      return;
   }

   vlog_node_t dt = p_data_type_or_implicit();
   p_list_of_param_assignments(mod, dt, param_kind, in_header);
}

static void p_local_parameter_declaration(vlog_node_t parent)
{
   // localparam data_type_or_implicit list_of_param_assignments
   //   | localparam type list_of_type_assignments

   BEGIN("local parameter declaration");

   consume(tLOCALPARAM);

   if (peek_nth(2) != tLPAREN && optional(tTYPE)) {
      p_list_of_type_assignments(parent, false);
      return;
   }

   vlog_node_t dt = p_data_type_or_implicit();
   p_list_of_param_assignments(parent, dt, V_LOCALPARAM, false);
}

////////////////////////////////////////////////////////////////////////////////
// Classes
//
// A method is stored in the scope that contains the class as a normal task or
// function called "class::method" which has the object as an additional first
// argument.  A static member is a variable in the same scope.  The class only
// has a reference to these.  The bodies of the methods and the initial values
// are parsed at the end of the class when all of the members are known.

static bool is_class(vlog_node_t v)
{
   return v != NULL && vlog_kind(v) == V_CLASS_DECL;
}

static bool is_method(vlog_node_t v)
{
   // True for a task or function which needs an object

   switch (vlog_kind(v)) {
   case V_FUNC_DECL:
   case V_TASK_DECL:
      return !!(vlog_flags(v) & VLOG_F_METHOD);
   default:
      return false;
   }
}

static bool is_subroutine(vlog_node_t v)
{
   const vlog_kind_t kind = vlog_kind(v);
   return kind == V_FUNC_DECL || kind == V_TASK_DECL;
}

static bool is_object_property(vlog_node_t v)
{
   return vlog_kind(v) == V_VAR_DECL && (vlog_flags(v) & VLOG_F_MEMBER);
}

static bool is_super(vlog_node_t v)
{
   return vlog_kind(v) == V_REF && vlog_ident(v) == ident_new("super");
}

static vlog_node_t this_reference(const char *name)
{
   // The object whose method is being parsed or NULL

   vlog_node_t subr = vlog_symtab_subr(symtab);
   if (subr == NULL || !is_method(subr))
      return NULL;

   vlog_node_t port = vlog_port(subr, 0);

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_loc(v, &state.last_loc);
   vlog_set_ident(v, ident_new(name));
   vlog_set_ref(v, port);
   return v;
}

static vlog_node_t p_implicit_class_handle(void)
{
   // this | super | this . super

   BEGIN("implicit class handle");

   bool super = one_of(tTHIS, tSUPER) == tSUPER;
   if (!super && peek() == tDOT && peek_nth(2) == tSUPER) {
      consume(tDOT);
      consume(tSUPER);
      super = true;
   }

   vlog_node_t v = this_reference(super ? "super" : "this");
   if (v == NULL) {
      parse_error(&state.last_loc, "%s can only be used in a method of a "
                  "class which is not static", super ? "super" : "this");

      v = vlog_new(V_REF);
      vlog_set_ident(v, error_marker());
      vlog_set_loc(v, &state.last_loc);
      return v;
   }

   if (super) {
      vlog_node_t class = vlog_get_type(v);
      if (vlog_base_class(class) == NULL)
         parse_error(&state.last_loc, "class %pQ does not extend another class",
                     vlog_ident(class));
      else if (peek() != tDOT)
         parse_error(&state.last_loc, "expected the name of a member after "
                     "super");
   }

   return v;
}

static void check_inherited(vlog_node_t d, ident_t id)
{
   // Check a name without a prefix which may be that of a member of a base
   // class

   vlog_node_t in;
   for (int nth = 0; (in = vlog_symtab_class(symtab, nth)) != NULL; nth++) {
      vlog_node_t owner = NULL;
      if (vlog_class_member(in, id, &owner) == d) {
         check_visible(d, owner, id);
         break;
      }
   }
}

static void check_visible(vlog_node_t d, vlog_node_t owner, ident_t id)
{
   // See 1800-2023 section 8.18

   vlog_flags_t flags = 0;
   switch (vlog_kind(d)) {
   case V_VAR_DECL:
   case V_FUNC_DECL:
   case V_TASK_DECL:
      flags = vlog_flags(d);
      break;
   default:
      return;
   }

   if (!(flags & (VLOG_F_LOCAL | VLOG_F_PROTECTED)))
      return;

   const bool local = !!(flags & VLOG_F_LOCAL);
   for (int nth = 0;; nth++) {
      vlog_node_t in = vlog_symtab_class(symtab, nth);
      if (in == NULL)
         break;
      else if (in == owner || (!local && vlog_is_derived(in, owner)))
         return;
   }

   diag_t *diag = diag_new(DIAG_ERROR, &state.last_loc);
   diag_printf(diag, "cannot use %s member %pQ of class %pQ here",
               local ? "local" : "protected", id, vlog_ident(owner));
   diag_hint(diag, vlog_loc(d), "%pQ declared here", id);
   diag_emit(diag);
}

static vlog_node_t p_method_arguments(vlog_node_t d, vlog_node_t object,
                                      ident_t id)
{
   // [ ( list_of_arguments ) ]

   EXTEND("method call");

   vlog_node_t v =
      vlog_new(vlog_kind(d) == V_TASK_DECL ? V_USER_TCALL : V_USER_FCALL);
   vlog_set_ident(v, vlog_ident(d));
   vlog_set_ref(v, d);
   vlog_set_loc(v, &state.last_loc);

   if (is_method(d)) {
      if (object == NULL) {
         parse_error(&state.last_loc, "an object is needed to call method "
                     "%pQ as it is not static", id);
         object = vlog_new(V_NULL);
         vlog_set_loc(object, &state.last_loc);
      }
      else if ((vlog_flags(d) & VLOG_F_ABSTRACT) && is_super(object))
         parse_error(&state.last_loc, "method %pQ is pure and does not have "
                     "a body", id);

      vlog_add_param(v, object);
   }

   if (optional(tLPAREN)) {
      p_list_of_arguments(v);
      consume(tRPAREN);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_class_member(vlog_node_t class, vlog_node_t object)
{
   // identifier [ ( list_of_arguments ) ]

   EXTEND("class member");

   if (object != NULL && is_super(object) && vlog_base_class(class) != NULL)
      class = vlog_base_class(class);

   ident_t id = p_identifier();

   vlog_node_t owner = NULL, d = vlog_class_member(class, id, &owner);
   if (d == NULL && object != NULL && icmp(id, "randomize")
       && !(vlog_flags(class) & VLOG_F_FORWARD))
      return p_randomize_method(class, V_SYS_FCALL);
   else if (d == NULL) {
      diag_t *diag = diag_new(DIAG_ERROR, &state.last_loc);
      if (vlog_flags(class) & VLOG_F_FORWARD)
         diag_printf(diag, "class %pQ must be declared before its members can "
                     "be used", vlog_ident(class));
      else if (icmp(id, "randomize") || icmp(id, "srandom")
               || icmp(id, "rand_mode") || icmp(id, "constraint_mode")
               || icmp(id, "get_randstate") || icmp(id, "set_randstate"))
         diag_printf(diag, "sorry, method %pQ of an object is not supported",
                     id);
      else
         diag_printf(diag, "class %pQ has no field named %pQ",
                     vlog_ident(class), id);
      diag_hint(diag, vlog_loc(class), "class declared here");
      diag_suppress(diag, id == error_marker());
      diag_emit(diag);

      if (optional(tLPAREN)) {
         for (int depth = 1; depth > 0 && peek() != tEOF; ) {
            const token_t tok = peek();
            skip_token();
            depth += (tok == tLPAREN) - (tok == tRPAREN);
         }
      }

      vlog_node_t v = vlog_new(V_REF);
      vlog_set_ident(v, error_marker());
      vlog_set_loc(v, &state.last_loc);
      vlog_symtab_lookup(symtab, v);
      return v;
   }

   check_visible(d, owner, id);

   if (is_subroutine(d))
      return p_method_arguments(d, object, id);

   vlog_node_t v;
   if (is_object_property(d) && object != NULL) {
      v = vlog_new(V_MEMBER_REF);
      vlog_set_value(v, object);
      vlog_set_ident(v, id);
   }
   else {
      if (is_object_property(d))
         parse_error(&state.last_loc, "an object is needed to use member %pQ "
                     "as it is not static", id);
      else if (is_data_type(d))
         parse_error(&state.last_loc, "data type %pQ cannot be used here", id);

      v = vlog_new(V_REF);
      vlog_set_ident(v, id);
   }

   vlog_set_ref(v, d);
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t member_of_this(vlog_node_t d, ident_t id, const char *name)
{
   // Member of the current object where the prefix is omitted

   vlog_node_t object = this_reference(name);
   if (object == NULL) {
      parse_error(&state.last_loc, "member %pQ cannot be used here as it is "
                  "not static", id);
      return NULL;
   }

   vlog_node_t v = vlog_new(V_MEMBER_REF);
   vlog_set_value(v, object);
   vlog_set_ident(v, id);
   vlog_set_ref(v, d);
   vlog_set_loc(v, &state.last_loc);
   return v;
}

static vlog_node_t make_reference(ident_t id)
{
   // Reference to the object with this name which was the last token

   vlog_node_t d = vlog_symtab_query(symtab, id);
   if (d != NULL)
      check_inherited(d, id);

   if (d != NULL && is_object_property(d)) {
      vlog_node_t v = member_of_this(d, id, "this");
      if (v != NULL)
         return v;
   }

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, id);
   vlog_set_loc(v, &state.last_loc);

   vlog_symtab_lookup(symtab, v);
   return v;
}

static ident_t member_name(vlog_node_t class, ident_t id)
{
   return ident_sprintf("%s::%s", istr(vlog_ident(class)), istr(id));
}

static vlog_node_t class_container(void)
{
   // Methods and static members are stored in this scope

   vlog_node_t scope = vlog_symtab_static_scope(symtab) ?: unit_node;
   assert(scope != NULL);
   return scope;
}

static void add_class_member(vlog_node_t class, vlog_node_t d, ident_t id)
{
   // Add a reference to a method or static member

   if (vlog_symtab_scope_class(symtab) == class)
      vlog_symtab_check_use(symtab, id, vlog_loc(d), is_subroutine(d),
                            is_subroutine(d));

   vlog_node_t owner, prev = vlog_class_member(class, id, &owner);
   if (prev != NULL && owner == class) {
      diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(d));
      diag_printf(diag, "duplicate declaration of %pQ", id);
      diag_hint(diag, vlog_loc(prev), "%pQ was previously declared here", id);
      diag_hint(diag, vlog_loc(d), "duplicate declaration");
      diag_emit(diag);
      return;
   }

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_loc(ref, vlog_loc(d));
   vlog_set_ident(ref, id);
   vlog_set_ref(ref, d);

   vlog_add_decl(class, ref);
}

static void capture_token(token_list_t *list)
{
   (void)peek();
   APUSH(*list, copy_token(&(state.tokenq[state.tokenq_tail])));
   skip_token();
}

static void capture_value(token_list_t *list)
{
   // Store the tokens of an expression up to the next comma or semicolon

   for (int depth = 0;;) {
      switch (peek()) {
      case tEOF:
      case tSEMI:
         return;
      case tCOMMA:
         if (depth == 0)
            return;
         break;
      case tLPAREN:
      case tLSQUARE:
      case tLBRACE:
         depth++;
         break;
      case tRPAREN:
      case tRSQUARE:
      case tRBRACE:
         depth--;
         break;
      default:
         break;
      }

      capture_token(list);
   }
}

static void capture_arguments(token_list_t *list)
{
   // Store the tokens between the parentheses

   consume(tLPAREN);

   for (int depth = 1; peek() != tEOF; ) {
      const token_t tok = peek();
      depth += (tok == tLPAREN) - (tok == tRPAREN);
      if (depth == 0)
         break;

      capture_token(list);
   }

   consume(tRPAREN);
}

static vlog_node_t p_initial_value(vlog_node_t d)
{
   if (peek() == tNEW && peek_nth(2) == tLSQUARE)
      return p_dynamic_array_new(vlog_value_type(d));
   else if (peek() == tNEW)
      return p_class_new(vlog_get_type(d));
   else
      return p_pattern_or_expression(d);
}

static class_spec_t *find_class_spec(vlog_node_t v)
{
   return class_specs != NULL ? hash_get(class_specs, v) : NULL;
}

static void push_class_scope(vlog_node_t class)
{
   vlog_node_t outer = class_outer != NULL ? hash_get(class_outer, class) : NULL;
   if (outer != NULL)
      push_class_scope(outer);
   else {
      const class_spec_t *cs = find_class_spec(class);
      vlog_scope_t *top = vlog_symtab_scope(symtab);
      if (cs != NULL)
         vlog_symtab_switch(symtab, cs->scope);
      APUSH(class_scopes, top);
   }

   vlog_symtab_push(symtab, class);
}

static void pop_class_scope(vlog_node_t class)
{
   vlog_symtab_pop(symtab);

   vlog_node_t outer = class_outer != NULL ? hash_get(class_outer, class) : NULL;
   if (outer != NULL)
      pop_class_scope(outer);
   else {
      vlog_symtab_switch(symtab, APOP(class_scopes));

      const class_spec_t *cs = find_class_spec(class);
      if (cs != NULL)
         vlog_symtab_leave(symtab, cs->scope,
                           open_container(cs->template->scope) != NULL);
   }
}

static vlog_node_t own_constructor(vlog_node_t class)
{
   // The constructor or NULL if no code is needed

   vlog_node_t owner, d = vlog_class_member(class, ident_new("new"), &owner);
   return d != NULL && owner == class ? d : NULL;
}

static bool is_constructor(vlog_node_t v)
{
   return vlog_kind(v) == V_FUNC_DECL && (vlog_flags(v) & VLOG_F_METHOD)
      && own_constructor(vlog_type(vlog_port(v, 0))) == v;
}

static void replay_member_value(void *arg)
{
   class_value_t *cv = arg;
   vlog_node_t d = cv->member;

   vlog_node_t object = this_reference("this");
   assert(object != NULL);

   vlog_node_t target = vlog_new(V_MEMBER_REF);
   vlog_set_ident(target, vlog_ident(d));
   vlog_set_value(target, object);
   vlog_set_ref(target, d);
   vlog_set_loc(target, vlog_loc(d));

   vlog_node_t v = vlog_new(V_BASSIGN);
   vlog_set_target(v, target);
   vlog_set_value(v, p_initial_value(d));
   vlog_set_loc(v, vlog_loc(d));

   if (peek() != tEOF)
      one_of(tCOMMA, tSEMI);

   cv->stmt = v;
}

static void replay_base_arguments(void *arg)
{
   p_list_of_arguments(arg);

   if (peek() != tEOF)
      one_of(tRPAREN);
}

static void p_constructor_start(vlog_node_t class, vlog_node_t func)
{
   // Statements before those in the source: assign the result, call the
   // constructor of the base class and then set the initial values, see
   // 1800-2023 section 8.7

   vlog_node_t result = vlog_new(V_REF);
   vlog_set_ident(result, vlog_ident(func));
   vlog_set_ref(result, func);
   vlog_set_loc(result, vlog_loc(func));

   vlog_node_t object = this_reference("this");
   vlog_set_loc(object, vlog_loc(func));

   vlog_node_t a = vlog_new(V_BASSIGN);
   vlog_set_target(a, result);
   vlog_set_value(a, object);
   vlog_set_loc(a, vlog_loc(func));
   vlog_add_stmt(func, a);

   vlog_node_t base = vlog_base_class(class);
   vlog_node_t ctor = base != NULL ? own_constructor(base) : NULL;

   token_list_t list = AINIT, *args = NULL;
   for (int i = 0; i < class_values.count; i++) {
      class_value_t *cv = AREF(class_values, i);
      if (cv->class == class && cv->member == NULL) {
         list = cv->tokens;
         args = &list;
      }
   }

   vlog_node_t call = vlog_new(V_USER_FCALL);
   vlog_set_loc(call, vlog_loc(func));

   vlog_node_t super = this_reference("super");
   vlog_set_loc(super, vlog_loc(func));
   vlog_add_param(call, super);

   if (ctor != NULL) {
      vlog_set_ident(call, vlog_ident(ctor));
      vlog_set_ref(call, ctor);
   }

   if (peek() == tSUPER && peek_nth(2) == tDOT && peek_nth(3) == tNEW) {
      consume(tSUPER);
      consume(tDOT);
      consume(tNEW);

      vlog_set_loc(call, &state.last_loc);

      if (base == NULL)
         parse_error(&state.last_loc, "class %pQ does not extend another class",
                     vlog_ident(class));
      else if (args != NULL)
         parse_error(&state.last_loc, "the arguments for the constructor of "
                     "the base class are already given after extends");

      if (optional(tLPAREN)) {
         if (peek() == tDEFAULT) {
            consume(tDEFAULT);
            parse_error(&state.last_loc, "sorry, default is not supported "
                        "here");
         }
         else
            p_list_of_arguments(call);

         consume(tRPAREN);
      }

      if (base != NULL && ctor == NULL && vlog_params(call) > 1)
         parse_error(vlog_loc(call), "the constructor of class %pQ does not "
                     "have arguments", vlog_ident(base));

      consume(tSEMI);
   }
   else if (args != NULL && ctor != NULL)
      replay_tokens(args, replay_base_arguments, call);

   if (ctor != NULL) {
      vlog_node_t s = vlog_new(V_VOID_CALL);
      vlog_set_value(s, call);
      vlog_set_loc(s, vlog_loc(call));
      vlog_add_stmt(func, s);
   }

   for (int i = 0; i < class_values.count; i++) {
      const class_value_t *cv = AREF(class_values, i);
      if (cv->class == class && cv->stmt != NULL)
         vlog_add_stmt(func, cv->stmt);
   }
}

static void replay_class_body(void *arg)
{
   class_body_t *cb = arg;
   vlog_node_t v = cb->node;

   if (vlog_kind(v) == V_VAR_DECL) {
      vlog_set_value(v, p_initial_value(v));
      if (peek() != tEOF)
         one_of(tCOMMA, tSEMI);
      return;
   }

   skip_over_attributes();

   while (peek() != tEOF && scan_block_item_declaration()) {
      p_block_item_declaration(v);
      skip_over_attributes();
   }

   if (cb->constructor)
      p_constructor_start(cb->class, v);

   while (peek() != tEOF) {
      vlog_node_t s = p_statement_or_null();
      if (s != NULL)
         vlog_add_stmt(v, s);
   }
}

static void parse_class_body(class_body_t *cb)
{
   char *save_reason = check_reason;
   check_reason = NULL;

   const vlog_flags_t save_lifetime = lifetime;
   const vlog_kind_t save_param = param_kind;
   const unsigned save_loop = loop_depth, save_fork = fork_depth;
   clocked_t *save_clocked = clocked;

   lifetime = VLOG_F_AUTOMATIC;
   param_kind = V_LOCALPARAM;
   loop_depth = fork_depth = 0;
   clocked = NULL;

   push_class_scope(cb->class);

   if (vlog_kind(cb->node) == V_VAR_DECL)
      replay_tokens(&(cb->tokens), replay_class_body, cb);
   else {
      vlog_symtab_push(symtab, cb->node);

      if (cb->constructor) {
         // The names of the arguments are not visible in the initial values
         // and another class may be added to the list
         for (int i = 0; i < class_values.count; i++) {
            class_value_t cv = AGET(class_values, i);
            if (cv.class == cb->class && cv.member != NULL) {
               replay_tokens(&(cv.tokens), replay_member_value, &cv);
               AREF(class_values, i)->stmt = cv.stmt;
            }
         }
      }

      const int nports = vlog_ports(cb->node);
      for (int i = 0; i < nports; i++) {
         vlog_node_t p = vlog_port(cb->node, i);
         if (vlog_has_ident(p) && vlog_ident(p) != ident_new("this"))
            vlog_symtab_put(symtab, p);
      }

      replay_tokens(&(cb->tokens), replay_class_body, cb);

      vlog_symtab_pop(symtab);
   }

   pop_class_scope(cb->class);

   lifetime = save_lifetime;
   param_kind = save_param;
   loop_depth = save_loop;
   fork_depth = save_fork;
   clocked = save_clocked;

   free(check_reason);
   check_reason = save_reason;
}

static void parse_class_bodies(void)
{
   // The statements can use classes that are declared later in the same
   // scope if there was a forward declaration

   vlog_node_t scope = class_container();

   body_depth++;

   for (int i = 0; i < class_bodies.count; i++) {
      class_body_t cb = AGET(class_bodies, i);
      if (cb.scope == scope && !cb.done) {
         AREF(class_bodies, i)->done = true;
         parse_class_body(&cb);
         free_tokens(&(cb.tokens), 0);
      }
   }

   if (--body_depth > 0)
      return;   // The lists are in use by the caller

   unsigned wptr = 0;
   for (int i = 0; i < class_bodies.count; i++) {
      if (!AREF(class_bodies, i)->done)
         class_bodies.items[wptr++] = class_bodies.items[i];
   }
   ATRIM(class_bodies, wptr);

   wptr = 0;
   for (int i = 0; i < class_values.count; i++) {
      class_value_t *cv = AREF(class_values, i);
      vlog_node_t ctor = own_constructor(cv->class);
      if (cv->scope != scope
          || (ctor != NULL && (vlog_flags(ctor) & VLOG_F_FORWARD)))
         class_values.items[wptr++] = *cv;
      else
         free_tokens(&(cv->tokens), 0);
   }
   ATRIM(class_values, wptr);
}

static void end_class_scope(void)
{
   // Called at the end of a module, package or compilation unit

   parse_class_bodies();

   vlog_node_t scope = class_container();

   unsigned wptr = 0;
   for (int i = 0; i < class_forwards.count; i++) {
      const class_forward_t cf = AGET(class_forwards, i);
      if (cf.scope != scope)
         class_forwards.items[wptr++] = cf;
      else if (vlog_flags(cf.node) & VLOG_F_FORWARD) {
         if (is_class(cf.node))
            parse_error(vlog_loc(cf.node), "no declaration of class %pQ in "
                        "this scope", vlog_ident(cf.node));
         else
            parse_error(vlog_loc(cf.node), "no body for extern method %pQ",
                        vlog_ident(cf.node));
      }
   }
   ATRIM(class_forwards, wptr);
}

static bool have_forward_class(void)
{
   vlog_node_t scope = class_container();
   for (int i = 0; i < class_forwards.count; i++) {
      const class_forward_t cf = AGET(class_forwards, i);
      if (cf.scope == scope && is_class(cf.node)
          && (vlog_flags(cf.node) & VLOG_F_FORWARD))
         return true;
   }

   return false;
}

static vlog_node_t new_class(ident_t id, const loc_t *loc)
{
   vlog_node_t v = vlog_new(V_CLASS_DECL);
   vlog_set_ident(v, id);
   vlog_set_ident2(v, vlog_symtab_qualified(symtab) ?: unit_scope());
   vlog_set_loc(v, loc);

   if (vlog_symtab_in_package(symtab))
      vlog_set_flags(v, VLOG_F_PACKAGE);

   return v;
}

static void declare_forward_class(ident_t id)
{
   vlog_node_t d = vlog_symtab_query(symtab, id);
   if (is_class(d) && !vlog_symtab_in_outer_scope(symtab, d))
      return;

   vlog_node_t v = new_class(id, &state.last_loc);
   vlog_set_flags(v, VLOG_F_FORWARD);
   vlog_symtab_put(symtab, v);

   const class_forward_t cf = { .node = v, .scope = class_container() };
   APUSH(class_forwards, cf);
}

static vlog_node_t p_class_new(vlog_node_t dt)
{
   // [ class_scope ] new [ ( list_of_arguments ) ]
   //    | new expression

   BEGIN("class new");

   consume(tNEW);

   if (dt == NULL || (vlog_kind(dt) != V_CLASS_DECL && !vlog_is_queue(dt))) {
      error_at(&state.last_loc, "new class expression must have class type");
      dt = NULL;
   }

   vlog_node_t v = vlog_new(V_CLASS_NEW);
   vlog_set_type(v, dt);
   vlog_set_loc(v, &state.last_loc);

   if (!is_class(dt)) {
      if (optional(tLPAREN)) {
         p_list_of_arguments(v);
         consume(tRPAREN);
      }

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   const vlog_flags_t flags = vlog_flags(dt);
   if (flags & VLOG_F_FORWARD)
      parse_error(&state.last_loc, "class %pQ must be declared before an "
                  "object can be created", vlog_ident(dt));
   else if (flags & VLOG_F_ABSTRACT)
      parse_error(&state.last_loc, "cannot create an object of virtual class "
                  "%pQ", vlog_ident(dt));

   if (scan(tID, tTHIS)) {
      vlog_node_t call = vlog_new(V_USER_FCALL);
      vlog_node_t func = copy_function(dt);
      vlog_set_ident(call, vlog_ident(func));
      vlog_set_ref(call, func);
      vlog_add_param(call, v);
      vlog_add_param(call, p_expression());
      vlog_set_loc(call, CURRENT_LOC);
      return call;
   }

   vlog_node_t owner = dt, ctor = own_constructor(dt);
   if (ctor == NULL) {
      if (optional(tLPAREN)) {
         if (peek() != tRPAREN) {
            parse_error(&state.last_loc, "the constructor of class %pQ does "
                        "not have arguments", vlog_ident(dt));
            p_list_of_arguments(v);
         }
         consume(tRPAREN);
      }

      vlog_set_loc(v, CURRENT_LOC);
      return v;
   }

   check_visible(ctor, owner, ident_new("new"));

   vlog_node_t call = vlog_new(V_USER_FCALL);
   vlog_set_ident(call, vlog_ident(ctor));
   vlog_set_ref(call, ctor);
   vlog_add_param(call, v);

   if (optional(tLPAREN)) {
      p_list_of_arguments(call);
      consume(tRPAREN);
   }

   vlog_set_loc(call, CURRENT_LOC);
   return call;
}

static vlog_node_t copy_function(vlog_node_t class)
{
   // Function which copies all the members of an object to a new one, see
   // 1800-2023 section 8.12

   vlog_node_t scope = class_container();
   ident_t base = member_name(class, ident_new("$copy")), name = base;

   const int nscope = vlog_decls(scope);
   for (int i = 0, nth = 2; i < nscope; i++) {
      vlog_node_t d = vlog_decl(scope, i);
      if (vlog_kind(d) != V_FUNC_DECL || vlog_ident(d) != name)
         continue;
      else if (vlog_type(d) == class)
         return d;

      // Class with the same name from another package
      name = ident_sprintf("%s%d", istr(base), nth++);
      i = -1;
   }

   const loc_t *loc = vlog_loc(class);

   vlog_node_t f = vlog_new(V_FUNC_DECL);
   vlog_set_ident(f, name);
   vlog_set_ident2(f, vlog_kind(scope) == V_NAMESPACE ? vlog_ident(scope)
                   : vlog_symtab_static_name(symtab));
   vlog_set_type(f, class);
   vlog_set_loc(f, loc);
   vlog_set_flags(f, VLOG_F_AUTOMATIC);

   if (vlog_kind(scope) == V_NAMESPACE || vlog_kind(scope) == V_PACKAGE)
      vlog_set_flags(f, VLOG_F_PACKAGE);

   vlog_node_t ports[2];
   for (int i = 0; i < 2; i++) {
      ports[i] = vlog_new(V_TF_PORT_DECL);
      vlog_set_ident(ports[i], ident_new(i == 0 ? "to" : "from"));
      vlog_set_subkind(ports[i], V_PORT_INPUT);
      vlog_set_type(ports[i], class);
      vlog_set_loc(ports[i], loc);
      vlog_add_port(f, ports[i]);
   }

   for (vlog_node_t c = class; c != NULL; c = vlog_base_class(c)) {
      const int ndecls = vlog_decls(c);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(c, i);
         if (!is_object_property(d))
            continue;
         else if (vlog_flags(d) & VLOG_F_EVENT) {
            warn_at(&state.last_loc, "sorry, the copy of an object of class "
                    "%pQ does not share the named event %pQ with the original",
                    vlog_ident(class), vlog_ident(d));
            continue;
         }

         vlog_node_t side[2];
         for (int j = 0; j < 2; j++) {
            vlog_node_t ref = vlog_new(V_REF);
            vlog_set_ident(ref, vlog_ident(ports[j]));
            vlog_set_ref(ref, ports[j]);
            vlog_set_loc(ref, loc);

            side[j] = vlog_new(V_MEMBER_REF);
            vlog_set_ident(side[j], vlog_ident(d));
            vlog_set_value(side[j], ref);
            vlog_set_ref(side[j], d);
            vlog_set_loc(side[j], loc);
         }

         vlog_node_t a = vlog_new(V_BASSIGN);
         vlog_set_target(a, side[0]);
         vlog_set_value(a, side[1]);
         vlog_set_loc(a, loc);
         vlog_add_stmt(f, a);
      }
   }

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_ident(ref, vlog_ident(ports[0]));
   vlog_set_ref(ref, ports[0]);
   vlog_set_loc(ref, loc);

   vlog_node_t r = vlog_new(V_RETURN);
   vlog_set_ref(r, f);
   vlog_set_value(r, ref);
   vlog_set_loc(r, loc);
   vlog_add_stmt(f, r);

   vlog_add_decl(scope, f);
   return f;
}

typedef enum {
   CQ_STATIC    = (1 << 0),
   CQ_CONST     = (1 << 1),
   CQ_LOCAL     = (1 << 2),
   CQ_PROTECTED = (1 << 3),
   CQ_VIRTUAL   = (1 << 4),
   CQ_PURE      = (1 << 5),
   CQ_EXTERN    = (1 << 6),
   CQ_RAND      = (1 << 7),
} class_qualifier_t;

static class_qualifier_t p_class_item_qualifiers(void)
{
   // property_qualifier | method_qualifier | extern | const

   static const struct {
      const char        *name;
      class_qualifier_t  mask;
   } names[] = {
      { "local",     CQ_LOCAL },
      { "protected", CQ_PROTECTED },
      { "pure",      CQ_PURE },
      { "extern",    CQ_EXTERN },
      { "rand",      CQ_RAND },
      { "randc",     CQ_RAND },
   };

   class_qualifier_t result = 0;
   for (;;) {
      switch (peek()) {
      case tSTATIC:
         consume(tSTATIC);
         result |= CQ_STATIC;
         break;
      case tAUTOMATIC:
         consume(tAUTOMATIC);
         break;
      case tVAR:
         consume(tVAR);
         break;
      case tCONST:
         consume(tCONST);
         result |= CQ_CONST;
         break;
      case tVIRTUAL:
         switch (peek_nth(2)) {
         case tFUNCTION:
         case tTASK:
         case tSTATIC:
         case tCONST:
            break;
         case tID:
            {
               ident_t id = peek_ident(2);
               if (icmp(id, "local") || icmp(id, "protected"))
                  break;
            }
            return result;   // Virtual interface
         default:
            return result;
         }

         consume(tVIRTUAL);
         result |= CQ_VIRTUAL;
         break;
      case tID:
         {
            ident_t id = peek_ident(1);
            class_qualifier_t mask = 0;
            for (int i = 0; i < ARRAY_LEN(names) && mask == 0; i++) {
               if (icmp(id, names[i].name))
                  mask = names[i].mask;
            }

            if (mask == 0)
               return result;

            consume(tID);
            result |= mask;
         }
         break;
      default:
         return result;
      }
   }
}

static void p_class_property(vlog_node_t class, class_qualifier_t qual)
{
   // { property_qualifier } data_declaration
   //   | const { class_item_qualifier } data_type const_identifier
   //       [ = constant_expression ] ;

   BEGIN("class property");

   if (qual & CQ_RAND)
      set_random_class(class);

   vlog_flags_t flags = 0;
   if ((qual & CQ_CONST) && (qual & CQ_STATIC))
      flags |= VLOG_F_CONST;
   if (qual & CQ_LOCAL)
      flags |= VLOG_F_LOCAL;
   if (qual & CQ_PROTECTED)
      flags |= VLOG_F_PROTECTED;

   const bool is_static = !!(qual & CQ_STATIC);

   vlog_node_t dt = p_data_type_or_implicit();

   do {
      ident_t id = p_identifier();

      vlog_node_t v = vlog_new(V_VAR_DECL);
      vlog_set_ident(v, is_static ? member_name(class, id) : id);
      vlog_set_type(v, dt);
      vlog_set_flags(v, flags);
      vlog_set_loc(v, &state.last_loc);

      while (peek() == tLSQUARE)
         vlog_add_range(v, p_variable_dimension());

      add_type_dimensions(v, dt);

      if (is_static) {
         if (vlog_flags(class) & VLOG_F_PACKAGE)
            vlog_set_flags(v, VLOG_F_PACKAGE);

         add_class_member(class, v, id);
         vlog_add_decl(class_container(), v);
      }
      else {
         vlog_set_flags(v, VLOG_F_MEMBER);

         vlog_node_t type = vlog_get_type(v);
         if (type != NULL && vlog_kind(type) == V_DATA_TYPE
             && vlog_subkind(type) == DT_EVENT) {
            vlog_set_type(v, make_integer_atom_type(DT_LONGINT));
            vlog_set_flags(v, VLOG_F_MEMBER | VLOG_F_EVENT);
         }

         vlog_node_t owner, prev = vlog_class_member(class, id, &owner);
         if (prev != NULL && owner == class)
            add_class_member(class, v, id);   // Reports the error
         else {
            vlog_symtab_check_use(symtab, id, vlog_loc(v), false, false);
            vlog_add_decl(class, v);
         }
      }

      if (optional(tEQ)) {
         if (is_static) {
            class_body_t cb = {
               .class = class,
               .node  = v,
               .scope = class_container(),
            };
            capture_value(&(cb.tokens));
            APUSH(class_bodies, cb);
         }
         else {
            class_value_t cv = {
               .class  = class,
               .member = v,
               .scope  = class_container(),
            };
            capture_value(&(cv.tokens));
            APUSH(class_values, cv);
         }
      }
   } while (optional(tCOMMA));

   consume(tSEMI);
}

static void add_this_port(vlog_node_t class, vlog_node_t subr)
{
   vlog_node_t p = vlog_new(V_TF_PORT_DECL);
   vlog_set_ident(p, ident_new("this"));
   vlog_set_subkind(p, V_PORT_INPUT);
   vlog_set_type(p, class);
   vlog_set_loc(p, vlog_loc(subr));

   vlog_add_port(subr, p);
}

static void check_override(vlog_node_t class, vlog_node_t v, ident_t id)
{
   // See 1800-2023 section 8.20

   vlog_node_t base = vlog_base_class(class);
   if (base == NULL)
      return;

   vlog_node_t owner, prev = vlog_class_member(base, id, &owner);
   if (prev == NULL || !is_method(prev)
       || !(vlog_flags(prev) & VLOG_F_VIRTUAL))
      return;

   if (!is_method(v) || vlog_kind(v) != vlog_kind(prev)
       || vlog_ports(v) != vlog_ports(prev)
       || (vlog_kind(v) == V_FUNC_DECL
           && vlog_has_type(v) != vlog_has_type(prev))) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(v));
      diag_printf(d, "the declaration of %pQ is not the same as that of the "
                  "virtual method in class %pQ", id, vlog_ident(owner));
      diag_hint(d, vlog_loc(prev), "virtual method declared here");
      diag_emit(d);
      return;
   }

   vlog_set_flags(v, VLOG_F_VIRTUAL);
}

static vlog_node_t new_method(vlog_node_t class, vlog_kind_t kind, ident_t id,
                              const loc_t *loc)
{
   vlog_node_t v = vlog_new(kind);
   vlog_set_ident(v, member_name(class, id));
   vlog_set_ident2(v, vlog_ident2(class));
   vlog_set_loc(v, loc);
   vlog_set_flags(v, VLOG_F_AUTOMATIC);

   if (vlog_flags(class) & VLOG_F_PACKAGE)
      vlog_set_flags(v, VLOG_F_PACKAGE);

   return v;
}

static void p_class_method(vlog_node_t class, class_qualifier_t qual)
{
   // { method_qualifier } task_declaration
   //    | { method_qualifier } function_declaration
   //    | pure virtual { class_item_qualifier } method_prototype ;
   //    | extern { method_qualifier } method_prototype ;
   //    | { method_qualifier } class_constructor_declaration
   //    | extern { method_qualifier } class_constructor_prototype

   BEGIN("class method");

   const bool is_task = one_of(tFUNCTION, tTASK) == tTASK;

   if (scan(tSTATIC, tAUTOMATIC) && p_lifetime() != VLOG_F_AUTOMATIC)
      parse_error(&state.last_loc, "a method of a class cannot have static "
                  "lifetime; the keyword static before %s declares a static "
                  "method", is_task ? "task" : "function");

   vlog_node_t dt = NULL;
   ident_t id;
   const bool is_new = !is_task && optional(tNEW);
   if (is_new) {
      dt = class;
      id = ident_new("new");
   }
   else {
      if (!is_task)
         dt = p_function_data_type_or_implicit();

      id = p_identifier();

      if (icmp(id, "pre_randomize") || icmp(id, "post_randomize"))
         set_random_class(class);   // These are not called
   }

   vlog_node_t v = new_method(class, is_task ? V_TASK_DECL : V_FUNC_DECL, id,
                              &state.last_loc);

   if (dt != NULL) {
      vlog_set_type(v, dt);

      if (!is_new) {
         vlog_node_t dims = vlog_new(V_TF_PORT_DECL);
         vlog_set_loc(dims, &state.last_loc);
         vlog_add_type_dimensions(v, dims);
         check_array_elements(vlog_type(v), "the result of a function");
      }
   }

   if (qual & CQ_LOCAL)
      vlog_set_flags(v, VLOG_F_LOCAL);
   if (qual & CQ_PROTECTED)
      vlog_set_flags(v, VLOG_F_PROTECTED);
   if (qual & CQ_VIRTUAL)
      vlog_set_flags(v, VLOG_F_VIRTUAL);

   if ((qual & CQ_STATIC) && (is_new || (qual & CQ_VIRTUAL)))
      parse_error(&state.last_loc, "method %pQ cannot be static", id);

   if (is_new || !(qual & CQ_STATIC)) {
      vlog_set_flags(v, VLOG_F_METHOD);
      add_this_port(class, v);
   }

   if (is_new && (qual & CQ_VIRTUAL))
      parse_error(&state.last_loc, "a constructor cannot be virtual");

   vlog_symtab_push(symtab, v);

   const vlog_kind_t old_param_kind = param_kind;
   param_kind = V_LOCALPARAM;

   if (optional(tLPAREN)) {
      if (peek() != tRPAREN)
         p_tf_port_list(v);
      consume(tRPAREN);
      consume(tSEMI);
   }
   else {
      consume(tSEMI);

      while (scan(tINPUT, tOUTPUT, tINOUT, tREF)
             || (peek() == tCONST && peek_nth(2) == tREF))
         p_tf_port_declaration(v);
   }

   param_kind = old_param_kind;
   vlog_symtab_pop(symtab);

   vlog_set_loc(v, CURRENT_LOC);

   if (!is_new)
      check_override(class, v, id);

   add_class_member(class, v, id);
   vlog_add_decl(class_container(), v);

   if (qual & CQ_PURE) {
      if (!(qual & CQ_VIRTUAL))
         parse_error(CURRENT_LOC, "a pure method must be virtual");
      else if (!(vlog_flags(class) & VLOG_F_ABSTRACT))
         parse_error(CURRENT_LOC, "a pure method can only be declared in a "
                     "virtual class");

      vlog_set_flags(v, VLOG_F_ABSTRACT);
      return;
   }
   else if (qual & CQ_EXTERN) {
      vlog_set_flags(v, VLOG_F_FORWARD);

      const class_forward_t cf = { .node = v, .scope = class_container() };
      APUSH(class_forwards, cf);
      return;
   }

   p_class_method_body(class, v, id);
}

static void p_class_method_body(vlog_node_t class, vlog_node_t v, ident_t id)
{
   // Statements up to and including the end of the task or function

   EXTEND("class method");

   class_body_t cb = {
      .class       = class,
      .node        = v,
      .scope       = class_container(),
      .constructor = id == ident_new("new"),
   };

   const token_t end = vlog_kind(v) == V_TASK_DECL ? tENDTASK : tENDFUNCTION;
   while (not_at_token(end))
      capture_token(&(cb.tokens));

   consume(end);

   if (optional(tCOLON)) {
      if (cb.constructor)
         consume(tNEW);
      else {
         ident_t name = p_identifier();
         if (id != name)
            error_at(&state.last_loc, "'%s' does not match %s name '%s'",
                     istr(name), end == tENDTASK ? "task" : "function",
                     istr(id));
      }
   }

   APUSH(class_bodies, cb);
}

static bool scan_extern_body(void)
{
   // True for the body of a method declared outside of the class after the
   // keyword function or task and the type

   return peek() == tID && peek_nth(2) == tSCOPE
      && (peek_nth(3) == tNEW
          || (peek_nth(3) == tID
              && (peek_nth(4) == tLPAREN || peek_nth(4) == tSEMI)));
}

static bool have_same_type(vlog_node_t a, vlog_node_t b)
{
   // False if two data types are certainly different

   while (vlog_kind(a) == V_TYPE_DECL && vlog_ranges(a) == 0)
      a = vlog_type(a);
   while (vlog_kind(b) == V_TYPE_DECL && vlog_ranges(b) == 0)
      b = vlog_type(b);

   if (a == b)
      return true;
   else if (is_class(a) || is_class(b))
      return false;
   else if (vlog_kind(a) == V_TYPE_DECL && vlog_kind(b) == V_TYPE_DECL) {
      const int nranges = vlog_ranges(a);
      if (nranges != vlog_ranges(b))
         return false;

      for (int i = 0; i < nranges; i++) {
         if (vlog_subkind(vlog_range(a, i)) != vlog_subkind(vlog_range(b, i)))
            return false;
      }

      return have_same_type(vlog_type(a), vlog_type(b));
   }
   else if (vlog_kind(a) != V_DATA_TYPE || vlog_kind(b) != V_DATA_TYPE)
      return !vlog_has_dynamic_dims(a) && !vlog_has_dynamic_dims(b);

   const data_type_t as = vlog_subkind(a), bs = vlog_subkind(b);
   if (as == bs && vlog_ranges(a) == 0 && vlog_ranges(b) == 0)
      return true;
   else if (vlog_is_real(a) || vlog_is_real(b) || as == DT_STRING
            || bs == DT_STRING)
      return as == bs;

   const vlog_node_t types[] = { a, b };
   for (int i = 0; i < 2; i++) {
      const int nranges = vlog_ranges(types[i]);
      for (int j = 0; j < nranges; j++) {
         vlog_node_t r = vlog_range(types[i], j);
         if (!vlog_has_left(r) || vlog_kind(vlog_left(r)) != V_NUMBER
             || vlog_kind(vlog_right(r)) != V_NUMBER)
            return true;   // Depends on a parameter
      }
   }

   return vlog_bits(a) == vlog_bits(b);
}

static void check_extern_signature(vlog_node_t v, vlog_node_t body, ident_t id,
                                   bool has_ports)
{
   // See 1800-2023 section 8.24

   const char *what = NULL;
   const loc_t *loc = vlog_loc(body);

   if (vlog_kind(v) == V_FUNC_DECL && id != ident_new("new")
       && (vlog_has_type(v) != vlog_has_type(body)
           || (vlog_has_type(v)
               && !have_same_type(vlog_type(v), vlog_type(body)))))
      what = "result";
   else if (has_ports) {
      const int first = !!(vlog_flags(v) & VLOG_F_METHOD);
      const int nports = vlog_ports(body);
      if (vlog_ports(v) - first != nports)
         what = "number of arguments";

      for (int i = 0; what == NULL && i < nports; i++) {
         vlog_node_t p0 = vlog_port(v, first + i), p1 = vlog_port(body, i);
         if (vlog_subkind(p0) != vlog_subkind(p1))
            what = "direction of an argument";
         else if (vlog_ranges(p0) != vlog_ranges(p1)
                  || !have_same_type(vlog_type(p0), vlog_type(p1)))
            what = "type of an argument";
         else
            continue;

         loc = vlog_loc(p1);
      }
   }

   if (what == NULL)
      return;

   diag_t *d = diag_new(DIAG_ERROR, loc);
   diag_printf(d, "the %s is not the same as in the extern declaration of %pQ",
               what, id);
   diag_hint(d, vlog_loc(v), "extern declaration is here");
   diag_hint(d, loc, "different declaration");
   diag_emit(d);
}

static void p_extern_body(bool is_task, vlog_node_t dt)
{
   // class_scope task_identifier | class_scope function_identifier
   //    | class_scope new

   EXTEND("extern method");

   ident_t cname = p_identifier();
   consume(tSCOPE);

   vlog_node_t class = vlog_symtab_query(symtab, cname), v = NULL;

   const bool is_new = optional(tNEW);
   ident_t id = is_new ? ident_new("new") : p_identifier();

   if (!is_class(class))
      parse_error(&state.last_loc, "%pQ is not a class", cname);
   else {
      // See 1800-2023 section 8.24
      if (vlog_symtab_in_outer_scope(symtab, class))
         rule_at(&state.last_loc, "the body of a method of class %pQ should "
                 "be in the same scope as the class", cname);

      vlog_node_t owner = NULL;
      v = vlog_class_member(class, id, &owner);
      if (v == NULL || owner != class || !is_subroutine(v)
          || !(vlog_flags(v) & VLOG_F_FORWARD)
          || (vlog_kind(v) == V_TASK_DECL) != is_task) {
         parse_error(&state.last_loc, "class %pQ does not have an extern "
                     "declaration of %s %pQ", cname,
                     is_task ? "task" : "function", id);
         v = NULL;
      }
      else
         vlog_clear_flags(v, VLOG_F_FORWARD);
   }

   if (v == NULL && peek() == tLPAREN) {
      token_list_t args = AINIT;
      capture_arguments(&args);
      free_tokens(&args, 0);
   }
   else if (v != NULL) {
      // The names of types are visible as in the class
      vlog_node_t body = vlog_new(is_task ? V_TASK_DECL : V_FUNC_DECL);
      vlog_set_loc(body, &state.last_loc);
      vlog_set_ident(body, id);
      vlog_set_ident2(body, vlog_ident2(class));
      vlog_set_flags(body, VLOG_F_AUTOMATIC);
      if (dt != NULL)
         vlog_set_type(body, dt);

      push_class_scope(class);
      vlog_symtab_push(symtab, body);

      const vlog_kind_t old_param_kind = param_kind;
      param_kind = V_LOCALPARAM;

      const bool has_ports = optional(tLPAREN);
      if (has_ports) {
         if (peek() != tRPAREN)
            p_tf_port_list(body);
         consume(tRPAREN);
      }

      param_kind = old_param_kind;
      vlog_symtab_pop(symtab);
      pop_class_scope(class);

      // The declarations of the arguments can follow the semicolon
      const token_t next = peek_nth(2);
      const bool is_old_style = next == tINPUT || next == tOUTPUT
         || next == tINOUT || next == tREF || next == tCONST;

      check_extern_signature(v, body, id,
                             has_ports || !is_old_style);
   }

   consume(tSEMI);

   if (v == NULL) {
      const token_t end = is_task ? tENDTASK : tENDFUNCTION;
      while (not_at_token(end))
         skip_token();

      consume(end);
      if (optional(tCOLON) && !optional(tNEW))
         p_identifier();
      return;
   }

   while (scan(tINPUT, tOUTPUT, tINOUT, tREF)) {
      while (not_at_token(tSEMI))
         skip_token();
      consume(tSEMI);
   }

   p_class_method_body(class, v, id);

   if (!have_forward_class())
      parse_class_bodies();
}

static void skip_braces(void)
{
   for (int depth = 0; peek() != tEOF; ) {
      const token_t tok = peek();
      skip_token();
      depth += (tok == tLBRACE) - (tok == tRBRACE);
      if (depth == 0)
         break;
   }
}

static void check_member_names(vlog_node_t class, int first)
{
   // The other declarations of a class are not in the same scope as its
   // properties

   const int ndecls = vlog_decls(class);
   for (int i = first; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(class, i);
      for (int j = 0; j < first; j++) {
         vlog_node_t prev = vlog_decl(class, j);
         if (vlog_ident(prev) == vlog_ident(d)) {
            diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(d));
            diag_printf(diag, "duplicate declaration of %pQ", vlog_ident(d));
            diag_hint(diag, vlog_loc(d), "duplicate declaration");
            diag_hint(diag, vlog_loc(prev), "%pQ was previously declared here",
                      vlog_ident(d));
            diag_emit(diag);
            break;
         }
      }
   }
}

static void p_class_item(vlog_node_t class)
{
   // { attribute_instance } class_property
   //   | { attribute_instance } class_method
   //   | { attribute_instance } class_constraint
   //   | { attribute_instance } class_declaration
   //   | { attribute_instance } covergroup_declaration
   //   | local_parameter_declaration ;
   //   | parameter_declaration | ;

   BEGIN("class item");

   optional_attributes();

   if (optional(tSEMI))
      return;

   const class_qualifier_t qual = p_class_item_qualifiers();
   const int ndecls = vlog_decls(class);

   switch (peek()) {
   case tVIRTUAL:
      if (peek_nth(2) == tCLASS)
         p_class_declaration(class);
      else
         p_class_property(class, qual);
      break;
   case tCLASS:
      p_class_declaration(class);
      break;
   case tFUNCTION:
   case tTASK:
      p_class_method(class, qual);
      break;
   case tTYPEDEF:
      {
         vlog_node_t v = p_type_declaration(class);
         if (v != NULL) {
            vlog_add_decl(class, v);
            check_member_names(class, ndecls);
         }
      }
      break;
   case tLOCALPARAM:
      p_local_parameter_declaration(class);
      check_member_names(class, ndecls);
      consume(tSEMI);
      break;
   case tPARAMETER:
      p_parameter_declaration(class, false);
      check_member_names(class, ndecls);
      consume(tSEMI);
      break;
   case tIMPORT:
      p_dpi_import(false);
      break;
   case tID:
      if (icmp(peek_ident(1), "constraint")) {
         // Only has an effect on the randomize method, which reports an error
         set_random_class(class);
         consume(tID);
         p_identifier();
         if (!optional(tSEMI))
            skip_braces();
         break;
      }
      else if (icmp(peek_ident(1), "covergroup")) {
         parse_error(&state.last_loc, "sorry, covergroups are not supported");
         while (not_at_token(tENDCLASS)) {
            const bool last = peek() == tID
               && icmp(peek_ident(1), "endgroup");
            skip_token();
            if (last)
               break;
         }

         if (optional(tCOLON))
            p_identifier();
         break;
      }
      // Fall-through
   default:
      p_class_property(class, qual);
      break;
   }
}

static vlog_node_t p_class_type(void)
{
   // ps_class_identifier [ parameter_value_assignment ]
   //   { :: class_identifier [ parameter_value_assignment ] }

   BEGIN("class type");

   vlog_node_t v = vlog_get_type(p_type_identifier());
   if (!is_class(v)) {
      parse_error(&state.last_loc, "the type after extends is not a class");
      return NULL;
   }
   else if (vlog_flags(v) & VLOG_F_FORWARD) {
      parse_error(&state.last_loc, "class %pQ must be declared before it can "
                  "be extended", vlog_ident(v));
      return NULL;
   }

   return v;
}

static void check_pure_methods(vlog_node_t class)
{
   // A class which is not virtual must have a body for every pure method

   for (vlog_node_t c = vlog_base_class(class); c; c = vlog_base_class(c)) {
      const int ndecls = vlog_decls(c);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t ref = vlog_decl(c, i);
         if (vlog_kind(ref) != V_REF)
            continue;

         vlog_node_t d = vlog_ref(ref), owner;
         if (!is_subroutine(d) || !(vlog_flags(d) & VLOG_F_ABSTRACT)
             || vlog_class_member(class, vlog_ident(ref), &owner) != d)
            continue;

         diag_t *diag = diag_new(DIAG_ERROR, vlog_loc(class));
         diag_printf(diag, "class %pQ does not have a body for pure method %pQ",
                     vlog_ident(class), vlog_ident(ref));
         diag_hint(diag, vlog_loc(d), "pure method declared here");
         diag_emit(diag);
      }
   }
}

static void p_class_body(vlog_node_t v)
{
   // [ extends class_type [ ( list_of_arguments ) ] ]
   //   [ implements interface_class_type { , interface_class_type } ] ;
   //   { class_item } endclass

   EXTEND("class declaration");

   class_value_t args = { .class = v, .scope = class_container() };

   if (optional(tEXTENDS)) {
      vlog_node_t base = p_class_type();
      if (base != NULL)
         vlog_set_type(v, base);

      if (peek() == tLPAREN) {
         capture_arguments(&(args.tokens));
         APUSH(class_values, args);
      }
   }

   if (peek() == tID && icmp(peek_ident(1), "implements")) {
      consume(tID);
      parse_error(&state.last_loc, "sorry, interface classes are not "
                  "supported");
      while (not_at_token(tSEMI))
         skip_token();
   }

   consume(tSEMI);

   vlog_symtab_push(symtab, v);

   const vlog_flags_t save_lifetime = lifetime;
   lifetime = VLOG_F_AUTOMATIC;

   while (not_at_token(tENDCLASS))
      p_class_item(v);

   lifetime = save_lifetime;

   vlog_symtab_pop(symtab);

   vlog_clear_flags(v, VLOG_F_FORWARD);

   if (!(vlog_flags(v) & VLOG_F_ABSTRACT))
      check_pure_methods(v);

   if (own_constructor(v) == NULL) {
      // Only needed to call the constructor of the base class and for the
      // initial values
      vlog_node_t base = vlog_base_class(v);
      bool need = base != NULL && own_constructor(base) != NULL;
      for (int i = 0; !need && i < class_values.count; i++)
         need = AGET(class_values, i).class == v;

      if (need) {
         ident_t id = ident_new("new");
         vlog_node_t f = new_method(v, V_FUNC_DECL, id, vlog_loc(v));
         vlog_set_type(f, v);
         vlog_set_flags(f, VLOG_F_METHOD);
         add_this_port(v, f);

         add_class_member(v, f, id);
         vlog_add_decl(class_container(), f);

         class_body_t cb = {
            .class       = v,
            .node        = f,
            .scope       = class_container(),
            .constructor = true,
         };
         APUSH(class_bodies, cb);
      }
   }
}

static void p_class_declaration(vlog_node_t parent)
{
   // [ virtual ] class [ lifetime ] class_identifier [ parameter_port_list ]
   //   [ extends class_type [ ( list_of_arguments ) ] ]
   //   [ implements interface_class_type { , interface_class_type } ] ;
   //   { class_item } endclass [ : class_identifier ]

   BEGIN("class declaration");

   const bool is_virtual = optional(tVIRTUAL);

   consume(tCLASS);

   if (scan(tSTATIC, tAUTOMATIC))
      (void)p_lifetime();

   ident_t name = p_identifier();

   vlog_node_t outer = NULL, v = NULL;
   if (vlog_kind(parent) == V_CLASS_DECL)
      outer = parent;

   if (outer != NULL) {
      v = new_class(member_name(outer, name), &state.last_loc);
      vlog_set_ident2(v, vlog_ident2(outer));
      if (vlog_flags(outer) & VLOG_F_PACKAGE)
         vlog_set_flags(v, VLOG_F_PACKAGE);

      if (class_outer == NULL)
         class_outer = hash_new(16);
      hash_put(class_outer, v, outer);

      add_class_member(outer, v, name);
      vlog_add_decl(class_container(), v);
   }
   else {
      vlog_node_t prev = vlog_symtab_query(symtab, name);
      if (is_class(prev) && (vlog_flags(prev) & VLOG_F_FORWARD)
          && vlog_is_writable(prev))
         v = prev;
      else {
         v = new_class(name, &state.last_loc);
         vlog_symtab_put(symtab, v);
      }

      vlog_add_decl(parent, v);
   }

   vlog_set_loc(v, &state.last_loc);

   if (is_virtual)
      vlog_set_flags(v, VLOG_F_ABSTRACT);

   const bool has_params = peek() == tHASH;
   if (has_params) {
      vlog_clear_flags(v, VLOG_F_FORWARD);
      declare_template(v);
   }
   else {
      vlog_set_flags(v, VLOG_F_FORWARD);   // Until the end
      p_class_body(v);
      consume(tENDCLASS);
   }

   if (optional(tCOLON)) {
      ident_t end_name = p_identifier();
      if (name != end_name)
         error_at(&state.last_loc, "'%s' does not match class name '%s'",
                  istr(end_name), istr(name));
   }

   vlog_set_loc(v, CURRENT_LOC);

   if (outer == NULL && !have_forward_class())
      parse_class_bodies();
}

////////////////////////////////////////////////////////////////////////////////
// Classes with parameters
//
// The source of the class is kept as a list of tokens which is parsed again
// for each different set of values of the parameters.  The name together with
// the values is replaced by a single identifier before it is seen by the other
// functions of the parser.

static bool is_template(vlog_node_t v)
{
   return is_class(v) && (vlog_flags(v) & VLOG_F_TEMPLATE);
}

static void add_class_spec(class_template_t *ct, vlog_node_t class,
                           vlog_node_t container, vlog_scope_t *scope,
                           int nparams)
{
   class_spec_t *cs = xcalloc(sizeof(class_spec_t));
   cs->class     = class;
   cs->template  = ct;
   cs->container = container;
   cs->scope     = scope;
   cs->nparams   = nparams;

   APUSH(ct->specs, cs);

   if (class_specs == NULL)
      class_specs = hash_new(16);
   hash_put(class_specs, class, cs);
}

static void store_tokens(vlog_node_t class, const token_list_t *list)
{
   // The source of a class with parameters is part of the package so that it
   // can be used when the package is loaded from a library

   if (vlog_params(class) == 0) {
      // The numbers of the tokens may change
      vlog_node_t v = vlog_new(V_TOKEN);
      vlog_set_loc(v, vlog_loc(class));
      vlog_set_ident(v, ident_new(PACKAGE_VERSION));
      vlog_add_param(class, v);
   }

   for (int i = 0; i < list->count; i++) {
      const tokenq_t *tok = &(list->items[i]);

      vlog_node_t v = vlog_new(V_TOKEN);
      vlog_set_subkind(v, tok->token);
      vlog_set_loc(v, &(tok->loc));

      switch (tok->token) {
      case tID:
      case tSYSTASK:
         vlog_set_ident(v, tok->lval.ident);
         break;
      case tUNSNUM:
      case tNUMBER:
      case tTIMELIT:
         vlog_set_ident(v, ident_new(tok->lval.str));
         break;
      case tSTRING:
         if (tb_len(tok->lval.text) > 0)
            vlog_set_ident(v, ident_new(tb_get(tok->lval.text)));
         break;
      case tREAL:
         vlog_set_ident(v, ident_sprintf("%.17g", tok->lval.real));
         break;
      default:
         break;
      }

      vlog_add_param(class, v);
   }

   vlog_node_t end = vlog_new(V_TOKEN);
   vlog_set_loc(end, vlog_loc(class));
   vlog_set_subkind(end, tEOF);
   vlog_add_param(class, end);
}

static class_template_t *load_template(vlog_node_t v)
{
   // The class was declared in a package from a library

   class_template_t *ct = xcalloc(sizeof(class_template_t));
   ct->node = v;
   APUSH(class_templates, ct);

   const int nparams = vlog_params(v);
   if (nparams == 0 || vlog_ident(vlog_param(v, 0)) != ident_new(PACKAGE_VERSION)) {
      diag_t *d = diag_new(DIAG_FATAL, &state.last_loc);
      diag_printf(d, "class %pQ was analysed with another version of "
                  PACKAGE_NAME, vlog_ident(v));
      diag_hint(d, vlog_loc(v), "analyse this package again");
      diag_emit(d);
      fatal_exit(EXIT_FAILURE);
   }

   token_list_t list = AINIT;
   bool first = true;
   for (int i = 1; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      tokenq_t tok = { .token = vlog_subkind(p), .loc = *vlog_loc(p) };
      switch (tok.token) {
      case tEOF:
         if (first)
            ct->tokens = list;
         else
            APUSH(ct->methods, list);
         first = false;
         list = (token_list_t)AINIT;
         continue;
      case tID:
      case tSYSTASK:
         tok.lval.ident = vlog_ident(p);
         break;
      case tUNSNUM:
      case tNUMBER:
      case tTIMELIT:
         tok.lval.str = xstrdup(istr(vlog_ident(p)));
         break;
      case tSTRING:
         tok.lval.text = tb_new();
         if (vlog_has_ident(p))
            tb_istr(tok.lval.text, vlog_ident(p));
         break;
      case tREAL:
         tok.lval.real = strtod(istr(vlog_ident(p)), NULL);
         break;
      default:
         break;
      }
      APUSH(list, tok);
   }

   // The package may already contain this class with some parameters
   vlog_node_t pack = vlog_package_of(v);
   LOCAL_TEXT_BUF tb = tb_new();
   tb_printf(tb, "%s#(", istr(vlog_ident(v)));

   const int ndecls = vlog_decls(pack);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(pack, i);
      if (is_class(d) && strncmp(istr(vlog_ident(d)), tb_get(tb),
                                 tb_len(tb)) == 0)
         add_class_spec(ct, d, pack, NULL, 0);
   }

   return ct;
}

static class_template_t *find_template(vlog_node_t v)
{
   class_template_t *ct = NULL;
   for (int i = 0; ct == NULL && i < class_templates.count; i++) {
      if (class_templates.items[i]->node == v)
         ct = class_templates.items[i];
   }

   if (ct == NULL) {
      if (!is_template(v) || vlog_is_writable(v))
         return NULL;

      ct = load_template(v);
   }

   if (!ct->closed && !vlog_is_writable(v)) {
      vlog_node_t pack = vlog_package_of(v);
      if (vlog_kind(pack) == V_PACKAGE)
         ct->scope = vlog_symtab_reopen(symtab, pack);
      ct->closed = true;
   }

   return ct;
}

static bool canonical_value(vlog_node_t v, text_buf_t *tb)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
   case V_STRING:
      tb_printf(tb, "%d'", number_width(vlog_number(v)));
      number_print(vlog_number(v), tb);
      return true;
   case V_REAL:
      tb_printf(tb, "%.17g", vlog_dval(v));
      return true;
   default:
      return false;
   }
}

static bool canonical_type(vlog_node_t v, text_buf_t *tb)
{
   // Text which is the same for matching types in every design unit.
   // Returns false for a type that can only be used in the current unit.

   while (vlog_kind(v) == V_TYPE_DECL && vlog_ranges(v) == 0
          && !(vlog_flags(v) & VLOG_F_TYPE_PARAM))
      v = vlog_type(v);

   switch (vlog_kind(v)) {
   case V_VIRTUAL_TYPE:
      {
         tb_printf(tb, "|%s.%s", istr(vlog_ident(v)),
                   vlog_has_ident2(v) ? istr(vlog_ident2(v)) : "");

         vlog_node_t iface = vlog_has_ref(v) ? vlog_ref(v) : NULL;
         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls && iface != NULL; i++) {
            vlog_node_t d = vlog_decl(v, i);
            if (vlog_kind(d) == V_TYPE_DECL) {
               tb_append(tb, '@');
               if (!canonical_type(vlog_type(d), tb))
                  return false;
               continue;
            }
            else if (vlog_kind(d) != V_LOCALPARAM)
               continue;

            vlog_node_t p = interface_member(iface, vlog_ident(d));
            if (p == NULL || vlog_kind(p) != V_PARAM_DECL)
               continue;

            tb_append(tb, ',');
            if (!canonical_value(vlog_value(d), tb))
               return false;
         }
         tb_append(tb, '|');
      }
      return true;
   case V_TYPE_DECL:
      if (vlog_flags(v) & VLOG_F_TYPE_PARAM)
         return false;
      tb_cat(tb, "[");
      break;
   case V_DATA_TYPE:
      tb_printf(tb, "<%d%c", vlog_subkind(v),
                (vlog_flags(v) & VLOG_F_SIGNED) ? 's' : 'u');
      if (vlog_has_value(v)) {
         tb_append(tb, '@');
         if (!canonical_type(vlog_value(v), tb))
            return false;
      }
      break;
   default:
      {
         if (vlog_is_writable(v))
            return false;

         ident_t unit;
         ptrdiff_t offset;
         object_locus(vlog_to_object(v), &unit, &offset);
         tb_printf(tb, "{%s+%"PRIiPTR"}", istr(unit), offset);
      }
      return true;
   }

   const int nranges = vlog_ranges(v);
   for (int i = 0; i < nranges; i++) {
      vlog_node_t r = vlog_range(v, i);
      tb_printf(tb, ",%d", vlog_subkind(r));

      if (vlog_has_type(r)) {
         tb_append(tb, '@');
         if (!canonical_type(vlog_type(r), tb))
            return false;
      }

      int64_t bound;
      if (vlog_has_left(r)) {
         if (!vlog_get_const(vlog_left(r), &bound))
            return false;
         tb_printf(tb, "%"PRIi64, bound);
      }

      const vlog_dimension_kind_t kind = vlog_subkind(r);
      if (kind == V_DIM_PACKED || kind == V_DIM_UNPACKED
          || kind == V_DIM_SIZE) {
         if (!vlog_get_const(vlog_right(r), &bound))
            return false;
         tb_printf(tb, ":%"PRIi64, bound);
      }
   }

   return !vlog_has_type(v) || canonical_type(vlog_type(v), tb);
}

static ident_t name_spec_unit(class_template_t *ct, vlog_node_t class,
                              int nparams)
{
   // Name of the design unit for a class with these values of the parameters
   // or NULL if the class cannot be shared with other design units

   LOCAL_TEXT_BUF tb = tb_new();
   ident_t pack = vlog_ident(vlog_package_of(ct->node));
   tb_printf(tb, "%s\n%s", istr(pack), istr(vlog_ident(ct->node)));

   for (int i = 0; i < nparams; i++) {
      vlog_node_t d = vlog_decl(class, i);
      tb_append(tb, '\n');

      if (vlog_kind(d) == V_TYPE_DECL) {
         if (!canonical_type(vlog_type(d), tb))
            return NULL;
         continue;
      }

      if (!canonical_value(vlog_value(d), tb))
         return NULL;
   }

   char hash[SHA_HEX_LEN];
   get_hex_hash(tb_get(tb), hash);

   return ident_sprintf("%s-%s$%.16s", istr(ident_rfrom(pack, '.')),
                        istr(vlog_ident(ct->node)), hash);
}

static bool copy_to_unit_cb(vlog_node_t v, void *context)
{
   return true;
}

static vlog_node_t copy_to_unit(vlog_node_t v)
{
   // Use the value of a parameter in another design unit

   while (vlog_kind(v) == V_TYPE_DECL && vlog_ranges(v) == 0)
      v = vlog_type(v);

   return vlog_is_writable(v) ? vlog_copy(v, copy_to_unit_cb, NULL) : v;
}

static void depends_cb(vlog_node_t v, void *context)
{
   bool *result = context;

   if (*result || !vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   switch (vlog_kind(d)) {
   case V_PARAM_DECL:
   case V_GENVAR_DECL:
      *result = true;
      break;
   case V_LOCALPARAM:
      if (vlog_has_value(d))
         vlog_visit_only(vlog_value(d), depends_cb, context, V_REF);
      break;
   default:
      break;
   }
}

static bool type_depends(vlog_node_t v)
{
   // True if the type depends on a parameter of a module

   bool result = false;
   while (!result) {
      switch (vlog_kind(v)) {
      case V_TYPE_DECL:
         if (vlog_flags(v) & VLOG_F_TYPE_PARAM)
            return true;
         break;
      case V_DATA_TYPE:
         break;
      default:
         return false;
      }

      const int nranges = vlog_ranges(v);
      for (int i = 0; i < nranges; i++)
         vlog_visit_only(vlog_range(v, i), depends_cb, &result, V_REF);

      if (!vlog_has_type(v))
         break;

      v = vlog_type(v);
   }

   return result;
}

static bool is_same_expr(vlog_node_t a, vlog_node_t b)
{
   // False if the values of the expressions may be different

   if (a == b)
      return true;
   else if (vlog_kind(a) != vlog_kind(b))
      return false;

   switch (vlog_kind(a)) {
   case V_NUMBER:
   case V_STRING:
      return number_width(vlog_number(a)) == number_width(vlog_number(b))
         && number_equal(vlog_number(a), vlog_number(b));
   case V_REAL:
      return vlog_dval(a) == vlog_dval(b);
   case V_REF:
      return vlog_has_ref(a) && vlog_has_ref(b) && vlog_ref(a) == vlog_ref(b);
   case V_UNARY:
      return vlog_subkind(a) == vlog_subkind(b)
         && is_same_expr(vlog_value(a), vlog_value(b));
   case V_BINARY:
      return vlog_subkind(a) == vlog_subkind(b)
         && is_same_expr(vlog_left(a), vlog_left(b))
         && is_same_expr(vlog_right(a), vlog_right(b));
   default:
      return false;
   }
}

static bool is_same_bound(vlog_node_t a, vlog_node_t b)
{
   int64_t ia, ib;
   if (vlog_get_const(a, &ia) && vlog_get_const(b, &ib))
      return ia == ib;
   else
      return is_same_expr(a, b);
}

static bool is_matching_type(vlog_node_t a, vlog_node_t b);

static bool is_same_range(vlog_node_t a, vlog_node_t b)
{
   if (vlog_subkind(a) != vlog_subkind(b) || vlog_has_left(a) != vlog_has_left(b)
       || vlog_has_type(a) != vlog_has_type(b))
      return false;
   else if (vlog_has_type(a) && !is_matching_type(vlog_type(a), vlog_type(b)))
      return false;

   switch (vlog_subkind(a)) {
   case V_DIM_PACKED:
   case V_DIM_UNPACKED:
      return is_same_bound(vlog_left(a), vlog_left(b))
         && is_same_bound(vlog_right(a), vlog_right(b));
   case V_DIM_SIZE:
      return is_same_bound(vlog_right(a), vlog_right(b));
   default:
      return !vlog_has_left(a) || is_same_bound(vlog_left(a), vlog_left(b));
   }
}

static bool is_matching_type(vlog_node_t a, vlog_node_t b)
{
   // See 1800-2023 section 6.22.1

   while (vlog_kind(a) == V_TYPE_DECL && vlog_ranges(a) == 0
          && !(vlog_flags(a) & VLOG_F_TYPE_PARAM))
      a = vlog_type(a);
   while (vlog_kind(b) == V_TYPE_DECL && vlog_ranges(b) == 0
          && !(vlog_flags(b) & VLOG_F_TYPE_PARAM))
      b = vlog_type(b);

   if (a == b)
      return true;
   else if (vlog_kind(a) != vlog_kind(b))
      return false;

   switch (vlog_kind(a)) {
   case V_TYPE_DECL:
      if ((vlog_flags(a) | vlog_flags(b)) & VLOG_F_TYPE_PARAM)
         return false;
      break;
   case V_DATA_TYPE:
      if (vlog_subkind(a) != vlog_subkind(b)
          || (vlog_flags(a) & VLOG_F_SIGNED) != (vlog_flags(b) & VLOG_F_SIGNED)
          || vlog_has_value(a) != vlog_has_value(b)
          || (vlog_has_value(a)
              && !is_matching_type(vlog_value(a), vlog_value(b))))
         return false;
      break;
   case V_VIRTUAL_TYPE:
      {
         LOCAL_TEXT_BUF atext = tb_new();
         LOCAL_TEXT_BUF btext = tb_new();
         return canonical_type(a, atext) && canonical_type(b, btext)
            && strcmp(tb_get(atext), tb_get(btext)) == 0;
      }
   default:
      return false;
   }

   const int nranges = vlog_ranges(a);
   if (nranges != vlog_ranges(b) || vlog_has_type(a) != vlog_has_type(b))
      return false;

   for (int i = 0; i < nranges; i++) {
      if (!is_same_range(vlog_range(a, i), vlog_range(b, i)))
         return false;
   }

   return !vlog_has_type(a) || is_matching_type(vlog_type(a), vlog_type(b));
}

static bool is_same_spec(vlog_node_t a, vlog_node_t b, int nparams)
{
   // Compare the values of the parameters which are the first declarations
   // of the class

   if (vlog_decls(a) < nparams || vlog_decls(b) < nparams)
      return false;

   for (int i = 0; i < nparams; i++) {
      vlog_node_t da = vlog_decl(a, i), db = vlog_decl(b, i);
      if (vlog_kind(da) != vlog_kind(db))
         return false;
      else if (vlog_kind(da) == V_TYPE_DECL) {
         if (!is_matching_type(vlog_type(da), vlog_type(db)))
            return false;
      }
      else if (!is_same_expr(vlog_value(da), vlog_value(db)))
         return false;
   }

   return true;
}

static void format_class_parameter(vlog_node_t d, text_buf_t *tb)
{
   if (vlog_kind(d) == V_TYPE_DECL) {
      vlog_node_t type = vlog_type(d);
      while (vlog_kind(type) == V_TYPE_DECL && vlog_ranges(type) == 0
             && (vlog_kind(vlog_type(type)) == V_TYPE_DECL
                 || vlog_kind(vlog_type(type)) == V_DATA_TYPE
                 || is_class(vlog_type(type))))
         type = vlog_type(type);

      if (vlog_kind(type) == V_TYPE_DECL || is_class(type))
         tb_istr(tb, vlog_ident(type));
      else
         vlog_type_name(type, tb);
      return;
   }

   vlog_node_t value = vlog_value(d);
   switch (vlog_kind(value)) {
   case V_NUMBER:
      {
         number_t n = vlog_number(value);
         if (number_is_defined(n) && number_width(n) <= 64)
            tb_printf(tb, "%"PRIi64, number_integer(n));
         else
            number_print(n, tb);
      }
      break;
   case V_STRING:
      {
         number_t n = vlog_number(value);
         for (int i = number_width(n) / 8 - 1; i >= 0; i--) {
            const uint8_t byte = number_byte(n, i);
            tb_append(tb, isalnum_iso88591(byte) ? byte : '_');
         }
      }
      break;
   case V_REAL:
      tb_printf(tb, "%.17g", vlog_dval(value));
      break;
   case V_REF:
      tb_istr(tb, vlog_ident(value));
      break;
   default:
      tb_cat(tb, "...");
      break;
   }
}

static ident_t name_class_spec(class_template_t *ct, vlog_node_t class,
                               int nparams)
{
   LOCAL_TEXT_BUF tb = tb_new();
   tb_istr(tb, vlog_ident(ct->node));
   tb_cat(tb, "#(");

   for (int i = 0; i < nparams; i++) {
      if (i > 0)
         tb_append(tb, ',');
      format_class_parameter(vlog_decl(class, i), tb);
   }

   tb_append(tb, ')');

   // This character separates the parts of a hierarchical name
   tb_replace(tb, '.', '_');

   ident_t base = ident_new(tb_get(tb)), name = base;
   for (int nth = 2; class_spec_names != NULL
           && hset_contains(class_spec_names, name); nth++)
      name = ident_sprintf("%s$%d", istr(base), nth);

   if (class_spec_names == NULL)
      class_spec_names = hset_new(16);
   hset_insert(class_spec_names, name);

   return name;
}

static void capture_class_parameter(token_list_t *list)
{
   // Store the tokens up to the next comma or the closing parenthesis

   for (int depth = 0;;) {
      switch (peek()) {
      case tEOF:
         return;
      case tSEMI:
      case tCOMMA:
         if (depth == 0)
            return;
         break;
      case tLPAREN:
      case tLSQUARE:
      case tLBRACE:
         depth++;
         break;
      case tRPAREN:
      case tRSQUARE:
      case tRBRACE:
         if (depth-- == 0)
            return;
         break;
      default:
         break;
      }

      capture_token(list);
   }
}

static void p_class_actuals(class_actuals_t *actuals)
{
   // ( [ list_of_parameter_value_assignments ] )

   EXTEND("class parameters");

   consume(tLPAREN);

   if (peek() != tRPAREN) {
      do {
         (void)peek();
         class_actual_t a = { .loc = state.tokenq[state.tokenq_tail].loc };
         if (optional(tDOT)) {
            a.name = p_identifier();
            consume(tLPAREN);
            capture_class_parameter(&(a.tokens));
            consume(tRPAREN);
         }
         else
            capture_class_parameter(&(a.tokens));

         APUSH(*actuals, a);
      } while (optional(tCOMMA));
   }

   consume(tRPAREN);
}

static void replay_class_actual(void *arg)
{
   // The value for a parameter is parsed in the scope where the class is
   // used

   vlog_node_t d = arg;

   if (vlog_kind(d) == V_TYPE_DECL)
      vlog_set_type(d, p_data_type());
   else if (is_implicit_data_type(vlog_type(d)))
      vlog_set_value(d, p_constant_param_expression());
   else
      vlog_set_value(d, p_mintypmax_expression(vlog_type(d)));

   if (peek() != tEOF)
      one_of(tCOMMA, tRPAREN);
}

static class_actual_t *find_class_actual(class_bind_t *cb, ident_t name,
                                         int nth)
{
   for (int i = 0; i < cb->actuals->count; i++) {
      class_actual_t *a = AREF(*(cb->actuals), i);
      if (a->name == NULL ? i == nth : a->name == name)
         return a;
   }

   return NULL;
}

static void p_class_parameter(class_bind_t *cb, vlog_node_t d, int nth)
{
   // [ = constant_param_expression ] | [ = data_type ]

   EXTEND("class parameters");

   const bool is_type = vlog_kind(d) == V_TYPE_DECL;

   if (peek() == tLSQUARE) {
      parse_error(&state.last_loc, "sorry, a parameter of a class cannot be "
                  "an array");
      while (peek() == tLSQUARE)
         (void)p_unpacked_dimension();
   }

   class_actual_t *a =
      nth < 0 ? NULL : find_class_actual(cb, vlog_ident(d), nth);

   if (cb->from != NULL) {
      if (a != NULL)
         a->used = true;

      if (optional(tEQ)) {
         token_list_t unused = AINIT;
         capture_class_parameter(&unused);
         free_tokens(&unused, 0);
      }

      vlog_node_t d0 = vlog_decl(cb->from, cb->nparams);
      if (is_type)
         vlog_set_type(d, copy_to_unit(vlog_type(d0)));
      else
         vlog_set_value(d, copy_to_unit(vlog_value(d0)));
   }
   else if (a != NULL) {
      a->used = true;

      if (optional(tEQ)) {
         token_list_t unused = AINIT;
         capture_class_parameter(&unused);
         free_tokens(&unused, 0);
      }

      vlog_scope_t *save = vlog_symtab_switch(symtab, cb->use);
      replay_tokens(&(a->tokens), replay_class_actual, d);
      vlog_symtab_switch(symtab, save);
   }
   else if (optional(tEQ)) {
      if (is_type)
         vlog_set_type(d, p_data_type());
      else if (is_implicit_data_type(vlog_type(d)))
         vlog_set_value(d, p_constant_param_expression());
      else
         vlog_set_value(d, p_mintypmax_expression(vlog_type(d)));
   }
   else {
      diag_t *diag = diag_new(DIAG_ERROR, &(cb->loc));
      diag_printf(diag, "missing value for parameter %pQ of class %pQ which "
                  "does not have a default", vlog_ident(d),
                  vlog_ident(cb->template->node));
      diag_hint(diag, vlog_loc(d), "%pQ declared here", vlog_ident(d));
      diag_emit(diag);
      cb->failed = true;
   }

   vlog_set_loc(d, &state.last_loc);

   if (is_type) {
      if (!vlog_has_type(d)) {
         vlog_set_type(d, logic_type());
         cb->failed = true;
      }
      else
         cb->dependent |= type_depends(vlog_type(d));
   }
   else if (!vlog_has_value(d)) {
      vlog_set_value(d, make_number(0, &state.last_loc));
      cb->failed = true;
   }
   else if (!cb->failed) {
      switch (vlog_fold_param(d)) {
      case VLOG_PARAM_CONST:     break;
      case VLOG_PARAM_DEPENDENT: cb->dependent = true; break;
      case VLOG_PARAM_ERROR:     cb->failed = true; break;
      }
   }
}

static void p_class_parameter_list(class_bind_t *cb)
{
   // # ( [ parameter_port_declaration { , parameter_port_declaration } ] )

   EXTEND("class parameters");

   consume(tHASH);
   consume(tLPAREN);

   vlog_node_t dt = NULL;
   bool is_type = false, is_local = false;
   int nth = 0;

   if (peek() != tRPAREN) {
      do {
         if (scan(tPARAMETER, tLOCALPARAM)) {
            is_local = one_of(tPARAMETER, tLOCALPARAM) == tLOCALPARAM;
            is_type = false;
            dt = NULL;
         }

         bool is_name = false;
         if (peek() == tID) {
            const token_t next = peek_nth(2);
            is_name = next == tEQ || next == tCOMMA || next == tRPAREN;
         }

         if (peek() == tTYPE && peek_nth(2) != tLPAREN) {
            consume(tTYPE);
            is_type = true;
         }
         else if (!is_name || (!is_type && dt == NULL)) {
            is_type = false;
            dt = p_data_type_or_implicit();
         }

         vlog_node_t d = vlog_new(is_type ? V_TYPE_DECL : V_LOCALPARAM);
         vlog_set_ident(d, p_identifier());
         vlog_set_loc(d, &state.last_loc);
         if (!is_type)
            vlog_set_type(d, dt);

         p_class_parameter(cb, d, is_local ? -1 : nth++);

         vlog_add_decl(cb->class, d);
         cb->nparams++;
      } while (optional(tCOMMA));
   }

   consume(tRPAREN);

   for (int i = 0; i < cb->actuals->count; i++) {
      const class_actual_t *a = AREF(*(cb->actuals), i);
      if (a->used)
         continue;

      if (a->name != NULL)
         error_at(&(a->loc), "class %pQ does not have a parameter named %pQ",
                  vlog_ident(cb->template->node), a->name);
      else
         error_at(&(a->loc), "too many parameters for class %pQ which has %d",
                  vlog_ident(cb->template->node), nth);
      cb->failed = true;
      break;
   }
}

static vlog_node_t open_container(vlog_scope_t *s)
{
   // Node which stores the declarations in this scope if more can be added

   vlog_scope_t *save = vlog_symtab_switch(symtab, s);
   vlog_node_t v = vlog_symtab_static_scope(symtab) ?: unit_node;
   vlog_symtab_switch(symtab, save);

   return v != NULL && vlog_is_writable(v) ? v : NULL;
}

static void store_class_spec(class_bind_t *cb)
{
   // The methods are stored in the scope which contains the declaration of
   // the class if possible so that the static members are shared

   class_template_t *ct = cb->template;

   vlog_node_t container = cb->dependent ? NULL : open_container(ct->scope);

   if (!cb->dependent && container == NULL && cb->early == NULL) {
      cb->shared = spec_unit != NULL
         || name_spec_unit(ct, cb->class, cb->nparams) != NULL;
      if (cb->shared && spec_unit != NULL) {
         cb->container = spec_unit;
         cb->qualified = vlog_ident(spec_unit);
         cb->package   = true;
         return;
      }
   }

   vlog_scope_t *save =
      vlog_symtab_switch(symtab, container != NULL ? ct->scope : cb->use);

   cb->container = container ?: class_container();
   cb->qualified = vlog_symtab_static_name(symtab) ?: unit_scope();
   cb->package   = vlog_symtab_in_package(symtab);

   vlog_symtab_switch(symtab, save);
}

static void replay_extern_method(void *arg)
{
   const bool is_task = one_of(tFUNCTION, tTASK) == tTASK;

   if (scan(tSTATIC, tAUTOMATIC))
      (void)p_lifetime();

   (void)peek_scope();   // The name may have parameters

   vlog_node_t dt = NULL;
   if (!is_task && !scan_extern_body())
      dt = p_function_data_type_or_implicit();

   (void)peek_scope();

   p_extern_body(is_task, dt);
}

static void add_extern_method(class_spec_t *cs, token_list_t *tokens)
{
   push_class_scope(cs->class);
   replay_tokens(tokens, replay_extern_method, NULL);
   pop_class_scope(cs->class);
}

typedef struct {
   class_bind_t *bind;
   ident_t       name;
   vlog_node_t   pack;
   vlog_node_t   result;
} find_spec_t;

static bool find_spec_unit_cb(lib_t lib, void *context)
{
   find_spec_t *fs = context;
   ident_t qual = ident_prefix(lib_name(lib), fs->name, '.');

   if (fs->result != NULL || lib_is_outdated(lib, qual))
      return fs->result == NULL;

   vlog_node_t unit = vlog_from_object(lib_get_generic(lib, qual, NULL));
   if (unit == NULL || vlog_kind(unit) != V_PACKAGE || vlog_decls(unit) < 2)
      return true;

   // The package with the declaration may have been analysed again
   vlog_node_t import = vlog_decl(unit, vlog_decls(unit) - 1);
   if (vlog_kind(import) != V_IMPORT_DECL || vlog_ref(import) != fs->pack)
      return true;

   vlog_node_t class = vlog_decl(unit, 0);
   if (vlog_kind(class) == V_TYPE_DECL)
      class = vlog_type(class);

   if (is_class(class)
       && is_same_spec(class, fs->bind->class, fs->bind->nparams))
      fs->result = class;

   return fs->result == NULL;
}

static vlog_node_t find_spec_unit(class_bind_t *cb)
{
   // The class may have been used with the same parameters in another unit

   class_template_t *ct = cb->template;
   ident_t name = name_spec_unit(ct, cb->class, cb->nparams);
   if (name == NULL)
      return NULL;

   find_spec_t fs = {
      .bind = cb,
      .name = name,
      .pack = vlog_package_of(ct->node),
   };
   if (find_spec_unit_cb(lib_work(), &fs))
      lib_for_all(find_spec_unit_cb, &fs);

   return fs.result;
}

static void replay_class(void *arg)
{
   class_bind_t *cb = arg;
   class_template_t *ct = cb->template;

   // The result is only used if there is no class with these values yet
   vlog_node_t v = cb->early ?: vlog_new(V_CLASS_DECL);
   vlog_set_ident(v, vlog_ident(ct->node));
   vlog_set_loc(v, &(cb->loc));
   cb->class = v;

   vlog_symtab_push(symtab, v);
   p_class_parameter_list(cb);
   vlog_symtab_pop(symtab);

   if (cb->failed)
      return;

   store_class_spec(cb);

   for (int i = 0; i < ct->specs.count; i++) {
      class_spec_t *cs = ct->specs.items[i];
      if (((vlog_flags(cs->class) & VLOG_F_PACKAGE)
           || cs->container == cb->container
           || vlog_symtab_inside(symtab, cs->container))
          && is_same_spec(cs->class, v, cb->nparams)) {
         if (cb->early != NULL)
            error_at(&(cb->loc), "sorry, class %pQ must be declared before "
                     "it can be used with different expressions for the same "
                     "parameters", vlog_ident(ct->node));
         cb->class = cs->class;
         return;
      }
   }

   if (cb->shared && cb->from == NULL) {
      vlog_node_t other = find_spec_unit(cb);
      if (other != NULL) {
         add_class_spec(ct, other, vlog_package_of(other), NULL, cb->nparams);
         cb->class = other;
         return;
      }
      else if (spec_unit == NULL) {
         cb->create = true;
         return;
      }
   }

   vlog_set_ident(v, name_class_spec(ct, v, cb->nparams));
   vlog_set_ident2(v, cb->qualified);
   vlog_set_loc(v, vlog_loc(ct->node));
   vlog_set_flags(v, VLOG_F_FORWARD | (vlog_flags(ct->node) & VLOG_F_ABSTRACT));
   if (cb->package)
      vlog_set_flags(v, VLOG_F_PACKAGE);

   vlog_symtab_store(cb->scope, cb->container, cb->qualified);

   add_class_spec(ct, v, cb->container, cb->scope, cb->nparams);

   class_spec_t *cs = find_class_spec(v);
   if (spec_unit != NULL && cb->from == NULL && cb->container == spec_unit)
      APUSH(unit_specs, cs);

   // The name without parameters is this class
   vlog_symtab_bind(symtab, vlog_ident(ct->node), v);

   // The parameters can be used after extends
   for (int i = 0; i < cb->nparams; i++) {
      vlog_node_t d = vlog_decl(v, i);
      vlog_symtab_bind(symtab, vlog_ident(d), d);
   }

   vlog_add_decl(cb->container, v);

   p_class_body(v);

   consume(tENDCLASS);

   for (int i = 0; i < ct->methods.count; i++)
      add_extern_method(cs, AREF(ct->methods, i));
}

static vlog_node_t bind_class(class_template_t *ct, class_actuals_t *actuals,
                              vlog_scope_t *use, vlog_node_t early,
                              vlog_node_t from, const loc_t *loc);

static vlog_node_t new_spec_unit(ident_t name)
{
   vlog_node_t v = vlog_new(V_PACKAGE);
   vlog_set_ident(v, ident_prefix(lib_name(lib_work()), name, '.'));
   vlog_set_loc(v, &state.last_loc);

   // Name of the scope which contains the static members
   LOCAL_TEXT_BUF tb = tb_new();
   for (const char *p = istr(name); *p != '\0'; p++)
      tb_append(tb, isalnum_iso88591(*p) ? *p : '_');
   vlog_set_ident2(v, ident_new(tb_get(tb)));

   return v;
}

static void store_spec_unit(vlog_node_t unit, class_template_t *ct)
{
   // The package must be elaborated first

   vlog_node_t d = vlog_new(V_IMPORT_DECL);
   vlog_set_loc(d, vlog_loc(unit));
   vlog_set_ref(d, vlog_package_of(ct->node));
   vlog_add_decl(unit, d);

   if (vlog_finish_unit(unit))
      lib_put_vlog(lib_work(), unit);
}

static vlog_node_t create_spec_unit(class_bind_t *cb)
{
   // A class from a package which is complete is stored in a design unit of
   // its own so that it is the same class with the same static members
   // everywhere.  Other classes with parameters that it needs are stored
   // there too as they may refer to each other.

   class_template_t *ct = cb->template;
   ident_t name = name_spec_unit(ct, cb->class, cb->nparams);

   object_arena_t *save_arena = begin_nested_arena();

   vlog_node_t save_atoms[ARRAY_LEN(atom_types)];
   memcpy(save_atoms, atom_types, sizeof(atom_types));
   memset(atom_types, '\0', sizeof(atom_types));

   typeof(class_bodies) save_bodies = class_bodies;
   typeof(class_values) save_values = class_values;
   typeof(class_forwards) save_forwards = class_forwards;
   const unsigned save_body_depth = body_depth;
   vlog_node_t save_unit_node = unit_node;

   memset(&class_bodies, '\0', sizeof(class_bodies));
   memset(&class_values, '\0', sizeof(class_values));
   memset(&class_forwards, '\0', sizeof(class_forwards));
   body_depth = 0;
   unit_node = NULL;

   spec_unit = new_spec_unit(name);

   vlog_node_t class = bind_class(ct, cb->actuals, cb->use, NULL, cb->class,
                                  &(cb->loc));

   store_spec_unit(spec_unit, ct);

   ACLEAR(class_bodies);
   ACLEAR(class_values);
   ACLEAR(class_forwards);

   freeze_global_arena();

   spec_unit = NULL;

   // The other classes in this unit can be found with their own names
   for (int i = 0; i < unit_specs.count; i++) {
      const class_spec_t *cs = AGET(unit_specs, i);
      ident_t alias = name_spec_unit(cs->template, cs->class, cs->nparams);
      if (alias == NULL)
         continue;

      (void)begin_nested_arena();

      vlog_node_t unit = new_spec_unit(alias);

      vlog_node_t d = vlog_new(V_TYPE_DECL);
      vlog_set_loc(d, vlog_loc(cs->class));
      vlog_set_ident(d, vlog_ident(cs->class));
      vlog_set_type(d, cs->class);
      vlog_add_decl(unit, d);

      store_spec_unit(unit, cs->template);

      freeze_global_arena();
   }
   ACLEAR(unit_specs);

   set_global_arena(save_arena);

   class_bodies = save_bodies;
   class_values = save_values;
   class_forwards = save_forwards;
   body_depth = save_body_depth;
   unit_node = save_unit_node;
   memcpy(atom_types, save_atoms, sizeof(atom_types));

   return class;
}

static vlog_node_t bind_class(class_template_t *ct, class_actuals_t *actuals,
                              vlog_scope_t *use, vlog_node_t early,
                              vlog_node_t from, const loc_t *loc)
{
   if (spec_depth == MAX_SPEC_DEPTH) {
      error_at(loc, "the declaration of class %pQ with these parameters needs "
               "an unlimited number of other classes", vlog_ident(ct->node));
      return ct->node;
   }

   const class_state_t save = {
      .lifetime     = lifetime,
      .param_kind   = param_kind,
      .loop_depth   = loop_depth,
      .fork_depth   = fork_depth,
      .clocked      = clocked,
      .check_reason = check_reason,
      .with_clause  = with_clause,
      .index_prefix = index_prefix,
      .untyped      = untyped_pattern,
      .plain        = plain_instance,
   };

   lifetime = 0;
   param_kind = V_LOCALPARAM;
   loop_depth = fork_depth = 0;
   clocked = NULL;
   check_reason = NULL;
   with_clause = NULL;
   index_prefix = NULL;
   plain_instance = false;
   untyped_pattern = false;
   spec_depth++;

   vlog_scope_t *save_scope = vlog_symtab_switch(symtab, use);

   // Another class is not complete yet so its members are not all known
   vlog_node_t in = vlog_symtab_class(symtab, 0);
   const bool later =
      from == NULL && in != NULL && (vlog_flags(in) & VLOG_F_FORWARD);

   class_bind_t cb = {
      .template = ct,
      .actuals  = actuals,
      .use      = use,
      .early    = early,
      .from     = from,
      .loc      = *loc,
      .scope    = vlog_symtab_nested(symtab, ct->scope),
   };

   // Until the values of the parameters are known
   vlog_symtab_store(cb.scope, class_container(),
                     vlog_symtab_static_name(symtab) ?: unit_scope());

   vlog_symtab_switch(symtab, cb.scope);

   replay_tokens(&(ct->tokens), replay_class, &cb);

   if (!cb.failed && !cb.create && !later && cb.container != NULL
       && !have_forward_class())
      parse_class_bodies();

   vlog_symtab_switch(symtab, save_scope);
   vlog_symtab_leave(symtab, cb.scope, open_container(ct->scope) != NULL);

   spec_depth--;
   lifetime = save.lifetime;
   param_kind = save.param_kind;
   loop_depth = save.loop_depth;
   fork_depth = save.fork_depth;
   clocked = save.clocked;
   check_reason = save.check_reason;
   with_clause = save.with_clause;
   index_prefix = save.index_prefix;
   untyped_pattern = save.untyped;
   plain_instance = save.plain;

   if (cb.create)
      return create_spec_unit(&cb);

   return cb.class;
}

static bool is_same_token_list(const token_list_t *a, const token_list_t *b)
{
   if (a->count != b->count)
      return false;

   for (int i = 0; i < a->count; i++) {
      const tokenq_t *ta = &(a->items[i]), *tb = &(b->items[i]);
      if (ta->token != tb->token)
         return false;

      switch (ta->token) {
      case tID:
      case tSYSTASK:
         if (ta->lval.ident != tb->lval.ident)
            return false;
         break;
      case tUNSNUM:
      case tNUMBER:
      case tTIMELIT:
         if (strcmp(ta->lval.str, tb->lval.str) != 0)
            return false;
         break;
      case tSTRING:
         if (strcmp(tb_get(ta->lval.text), tb_get(tb->lval.text)) != 0)
            return false;
         break;
      case tREAL:
         if (ta->lval.real != tb->lval.real)
            return false;
         break;
      default:
         break;
      }
   }

   return true;
}

static void free_actuals(class_actuals_t *actuals)
{
   for (int i = 0; i < actuals->count; i++)
      free_tokens(&(AREF(*actuals, i)->tokens), 0);
   ACLEAR(*actuals);
}

static vlog_node_t early_class(vlog_node_t d, class_actuals_t *actuals,
                               const loc_t *loc)
{
   // Only the name is known yet: the node is completed by declare_template.
   // Takes the contents of ACTUALS.

   class_template_t *ct = find_template(d);
   if (ct == NULL) {
      ct = xcalloc(sizeof(class_template_t));
      ct->node = d;
      APUSH(class_templates, ct);
   }

   vlog_node_t outer =
      vlog_symtab_class(symtab, 0) ?: vlog_symtab_static_scope(symtab);

   for (int i = 0; i < ct->early.count; i++) {
      const early_class_t *ec = AREF(ct->early, i);
      if (ec->outer != outer || ec->actuals.count != actuals->count)
         continue;

      bool same = true;
      for (int j = 0; same && j < actuals->count; j++) {
         const class_actual_t *a = &(ec->actuals.items[j]);
         const class_actual_t *b = &(actuals->items[j]);
         same = a->name == b->name
            && is_same_token_list(&(a->tokens), &(b->tokens));
      }

      if (same) {
         free_actuals(actuals);
         return ec->class;
      }
   }

   vlog_node_t v = vlog_new(V_CLASS_DECL);
   vlog_set_ident(v, ident_sprintf("%s#(...)", istr(vlog_ident(d))));
   vlog_set_ident2(v, vlog_ident2(d));
   vlog_set_loc(v, loc);
   vlog_set_flags(v, VLOG_F_FORWARD | (vlog_flags(d) & VLOG_F_PACKAGE));

   early_class_t ec = {
      .class = v,
      .outer = outer,
      .use   = vlog_symtab_scope(symtab),
      .loc   = *loc,
   };

   for (int i = 0; i < actuals->count; i++)
      APUSH(ec.actuals, AGET(*actuals, i));
   ACLEAR(*actuals);

   APUSH(ct->early, ec);
   return v;
}

static vlog_node_t specialise_class(vlog_node_t d, class_actuals_t *actuals,
                                    const loc_t *loc)
{
   const class_spec_t *cs = find_class_spec(d);
   class_template_t *ct = cs != NULL ? cs->template : find_template(d);
   assert(ct != NULL);

   return bind_class(ct, actuals, vlog_symtab_scope(symtab), NULL, NULL,
                     loc);
}

static vlog_node_t default_class(vlog_node_t d)
{
   // The name of a class with parameters without any value uses the defaults

   if (!is_template(d))
      return d;

   class_template_t *ct = find_template(d);
   vlog_node_t scope = vlog_symtab_static_scope(symtab);
   if (ct->defaults == NULL || ct->used_in != scope) {
      class_actuals_t none = AINIT;
      ct->defaults = specialise_class(d, &none, &state.last_loc);
      ct->used_in  = scope;
   }

   return ct->defaults;
}

static vlog_node_t unadorned_class(vlog_node_t d, ident_t id)
{
   // The name of the enclosing class without parameters is that of the class
   // with the default values when it is not the prefix of ::, see 1800-2023
   // section 8.25

   const class_spec_t *cs = is_class(d) ? find_class_spec(d) : NULL;
   if (cs == NULL || vlog_ident(cs->template->node) != id)
      return default_class(d);

   const int base_errors = error_count();
   vlog_node_t v = default_class(cs->template->node);
   if (v == d || error_count() != base_errors)
      return d;

   diag_t *diag = diag_new(DIAG_WARN, &state.last_loc);
   diag_printf(diag, "the name %pQ without parameters is the class with the "
               "default values of the parameters and not the enclosing class",
               id);
   diag_hint(diag, &state.last_loc, "this is class %pQ", vlog_ident(v));
   diag_emit(diag);

   return v;
}

static void replace_class_name(void)
{
   // Replace [ class_scope | package_scope ] class_identifier # ( ... ) by
   // the name of the class which has these parameters

   while (peek() == tID) {
      int ntokens = 1;
      while (ntokens + 5 < TOKENQ_SIZE && peek_nth(ntokens + 1) == tSCOPE
             && peek_nth(ntokens + 2) == tID)
         ntokens += 2;

      if (peek_nth(ntokens + 1) != tHASH || peek_nth(ntokens + 2) != tLPAREN)
         return;

      int pos = 1;
      ident_t prefix = peek_ident(1);
      vlog_node_t d;
      if (ntokens > 1 && is_unit_prefix(prefix)) {
         d = vlog_symtab_query_unit(symtab, peek_ident(3));
         pos = 3;
      }
      else {
         d = vlog_symtab_query(symtab, prefix);
         if (ntokens > 1 && scope_class(d) == NULL) {
            vlog_node_t pack = find_package(prefix);
            d = pack == NULL ? NULL
               : vlog_symtab_query_package(symtab, pack, peek_ident(3));
            pos = 3;
         }
      }

      for (; d != NULL && pos < ntokens; pos += 2) {
         vlog_node_t class = scope_class(d), owner;
         d = class == NULL ? NULL
            : vlog_class_member(class, peek_ident(pos + 2), &owner);
      }

      if (!is_class(d))
         return;

      const bool early = (vlog_flags(d) & VLOG_F_FORWARD)
         && find_class_spec(d) == NULL && !vlog_symtab_inside(symtab, d);
      const bool empty = peek_nth(ntokens + 3) == tRPAREN;
      const bool plain = !is_template(d) && find_class_spec(d) == NULL;
      if (plain && !early && !empty)
         return;

      const loc_t start_loc = state.start_loc, last_loc = state.last_loc;
      const yylval_t last_lval = state.last_lval;
      const loc_t loc = state.tokenq[state.tokenq_tail].loc;

      for (int i = 0; i < ntokens + 1; i++)
         drop_token(&state);

      class_actuals_t actuals = AINIT;
      p_class_actuals(&actuals);

      vlog_node_t class = d;
      if (early)
         class = early_class(d, &actuals, &loc);
      else if (!plain)
         class = specialise_class(d, &actuals, &loc);

      free_actuals(&actuals);

      // This is not the name of anything in the source
      ident_t name = ident_sprintf("%s#%p", istr(vlog_ident(class)), class);
      vlog_symtab_put_global(symtab, name, class);

      state.start_loc = start_loc;
      state.last_loc  = last_loc;
      state.last_lval = last_lval;

      state.tokenq_tail = (state.tokenq_tail - 1) & (TOKENQ_SIZE - 1);
      assert(state.tokenq_tail != state.tokenq_head);

      state.tokenq[state.tokenq_tail] =
         (tokenq_t){ .token = tID, .lval = { .ident = name }, .loc = loc };
   }
}

static void capture_class(token_list_t *list)
{
   // Store the tokens up to and including the end of the class

   for (int depth = 1; depth > 0 && peek() != tEOF; ) {
      const token_t tok = peek();
      if (tok == tTYPEDEF && peek_nth(2) == tCLASS)
         capture_token(list);
      else if (tok == tCLASS)
         depth++;
      else if (tok == tENDCLASS)
         depth--;

      capture_token(list);
   }
}

static void declare_template(vlog_node_t v)
{
   class_template_t *ct = find_template(v);
   if (ct == NULL) {
      ct = xcalloc(sizeof(class_template_t));
      APUSH(class_templates, ct);
   }

   ct->node  = v;
   ct->scope = vlog_symtab_scope(symtab);

   capture_class(&(ct->tokens));

   vlog_set_flags(v, VLOG_F_TEMPLATE);

   if (unit_node == NULL && vlog_symtab_in_package(symtab))
      store_tokens(v, &(ct->tokens));

   for (int i = 0; i < ct->early.count; i++) {
      early_class_t ec = AGET(ct->early, i);
      bind_class(ct, &(ec.actuals), ec.use, ec.class, NULL,
                 &(ec.loc));
      free_actuals(&(ec.actuals));
   }
   ACLEAR(ct->early);
}

static bool p_template_method(void)
{
   // The body of a method outside of a class with parameters

   if (class_templates.count == 0)
      return false;

   vlog_node_t d = NULL;
   int depth = 0;
   bool has_values = false;
   for (int n = 2; n < TOKENQ_SIZE - 4; n++) {
      const token_t tok = peek_nth(n);
      if (tok == tEOF || tok == tSEMI)
         return false;
      else if (tok == tHASH && peek_nth(n + 1) == tLPAREN) {
         n++;
         depth = 1;
      }
      else if (tok == tLPAREN) {
         if (depth == 0)
            return false;
         depth++;
      }
      else if (tok == tRPAREN)
         depth--;
      else if (tok == tID && depth == 0
               && (peek_nth(n + 1) == tSCOPE || peek_nth(n + 1) == tHASH)) {
         d = vlog_symtab_query(symtab, peek_ident(n));

         // The name of a type may have a similar prefix
         int m = n + 1;
         has_values = peek_nth(m) == tHASH;
         if (has_values) {
            int nested = 0;
            do {
               m++;
               nested += (peek_nth(m) == tLPAREN) - (peek_nth(m) == tRPAREN);
            } while (nested > 0 && m < TOKENQ_SIZE - 4);
            m++;
         }

         if (is_template(d) && peek_nth(m) == tSCOPE
             && (peek_nth(m + 1) == tNEW
                 || (peek_nth(m + 1) == tID
                     && (peek_nth(m + 2) == tLPAREN
                         || peek_nth(m + 2) == tSEMI))))
            break;
         d = NULL;
      }
   }

   if (d == NULL)
      return false;

   class_template_t *ct = find_template(d);
   assert(ct != NULL);

   if (has_values)
      error_at(&(state.tokenq[state.tokenq_tail].loc), "the body of a method "
               "of class %pQ must have the name of the class without "
               "parameters", vlog_ident(d));

   const token_t end = peek() == tTASK ? tENDTASK : tENDFUNCTION;

   token_list_t tokens = AINIT;
   while (not_at_token(end))
      capture_token(&tokens);
   capture_token(&tokens);

   if (optional(tCOLON) && !optional(tNEW))
      p_identifier();

   APUSH(ct->methods, tokens);

   if (vlog_params(d) > 0 && vlog_is_writable(d))
      store_tokens(d, &tokens);

   for (int i = 0; i < ct->specs.count; i++)
      add_extern_method(ct->specs.items[i], &tokens);

   return true;
}

static void free_templates(void)
{
   for (int i = 0; i < class_templates.count; i++) {
      class_template_t *ct = class_templates.items[i];
      free_tokens(&(ct->tokens), 0);

      for (int j = 0; j < ct->methods.count; j++)
         free_tokens(AREF(ct->methods, j), 0);
      ACLEAR(ct->methods);

      for (int j = 0; j < ct->early.count; j++)
         free_actuals(&(AREF(ct->early, j)->actuals));
      ACLEAR(ct->early);

      for (int j = 0; j < ct->specs.count; j++)
         free(ct->specs.items[j]);
      ACLEAR(ct->specs);

      free(ct);
   }
   ACLEAR(class_templates);

   if (class_specs != NULL) {
      hash_free(class_specs);
      class_specs = NULL;
   }

   if (class_spec_names != NULL) {
      hset_free(class_spec_names);
      class_spec_names = NULL;
   }
}

static void p_block_item_declaration(vlog_node_t parent)
{
   // { attribute_instance } data_declaration
   //   | { attribute_instance } local_parameter_declaration ;
   //   | { attribute_instance } parameter_declaration ;
   //   | { attribute_instance } overload_declaration
   //   | { attribute_instance } let_declaration

   BEGIN("block item declaration");

   optional_attributes();

   if (scan_let_declaration()) {
      p_let_declaration(parent);
      return;
   }

   switch (peek()) {
   case tREG:
   case tSTRUCT:
   case tUNION:
   case tTYPEDEF:
   case tENUM:
   case tSVINT:
   case tINTEGER:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tBIT:
   case tLOGIC:
   case tSHORTINT:
   case tLONGINT:
   case tBYTE:
   case tSTRINGK:
   case tCHANDLE:
   case tTYPE:
   case tTIME:
   case tCONST:
   case tVAR:
   case tSTATIC:
   case tAUTOMATIC:
   case tIMPORT:
   case tID:
   case tEVENT:
   case tVIRTUAL:
      p_data_declaration(parent, V_LOCAL_DECL);
      break;
   case tLOCALPARAM:
      p_local_parameter_declaration(parent);
      consume(tSEMI);
      break;
   case tPARAMETER:
      p_parameter_declaration(parent, false);
      consume(tSEMI);
      break;
   default:
      should_not_reach_here();
   }
}

static void p_package_or_generate_item_declaration(vlog_node_t parent)
{
   // net_declaration | data_declaration | task_declaration
   //   | function_declaration | checker_declaration | dpi_import_export
   //   | extern_constraint_declaration | class_declaration
   //   | class_constructor_declaration | local_parameter_declaration ;
   //   | parameter_declaration ; | covergroup_declaration
   //   | overload_declaration | assertion_item_declaration | ;

   BEGIN("package or generate item declaration");

   switch (peek()) {
   case tWIRE:
   case tUWIRE:
   case tSUPPLY0:
   case tSUPPLY1:
   case tTRI:
   case tTRI0:
   case tTRI1:
   case tTRIAND:
   case tTRIOR:
   case tTRIREG:
   case tWAND:
   case tWOR:
   case tINTERCONNECT:
      p_net_declaration(parent);
      break;
   case tREG:
   case tSTRUCT:
   case tUNION:
   case tTYPEDEF:
   case tENUM:
   case tSVINT:
   case tINTEGER:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tTIME:
   case tEVENT:
   case tVAR:
   case tCONST:
   case tSTATIC:
   case tAUTOMATIC:
   case tLOGIC:
   case tBIT:
   case tSHORTINT:
   case tLONGINT:
   case tBYTE:
   case tSTRINGK:
   case tCHANDLE:
   case tTYPE:
   case tIMPORT:
      p_data_declaration(parent, V_VAR_DECL);
      break;
   case tID:
      if (scan_let_declaration())
         p_let_declaration(parent);
      else
         p_data_declaration(parent, V_VAR_DECL);
      break;
   case tPROPERTY:
   case tSEQUENCE:
      p_property_declaration();
      break;
   case tTASK:
      if (!p_template_method()) {
         vlog_node_t d = p_task_declaration();
         if (d != NULL)
            vlog_add_decl(parent, d);
      }
      break;
   case tFUNCTION:
      if (!p_template_method()) {
         vlog_node_t d = p_function_declaration();
         if (d != NULL)
            vlog_add_decl(parent, d);
      }
      break;
   case tEXPORT:
      p_dpi_export();
      break;
   case tLOCALPARAM:
      p_local_parameter_declaration(parent);
      consume(tSEMI);
      break;
   case tPARAMETER:
      p_parameter_declaration(parent, false);
      consume(tSEMI);
      break;
   case tVIRTUAL:
      if (peek_nth(2) != tCLASS) {
         p_data_declaration(parent, V_VAR_DECL);
         break;
      }
      // Fall-through
   case tCLASS:
      p_class_declaration(parent);
      break;
   case tSEMI:
      consume(tSEMI);   // Null item
      break;
   default:
      one_of(tWIRE, tUWIRE, tSUPPLY0, tSUPPLY1, tTRI, tTRI0, tTRI1, tTRIAND,
             tTRIOR, tTRIREG, tWAND, tWOR, tINTERCONNECT, tREG, tSTRUCT, tUNION,
             tTYPEDEF, tENUM, tSVINT, tINTEGER, tSVREAL, tSHORTREAL, tREALTIME,
             tTIME, tEVENT, tID, tVAR, tCONST, tSTATIC, tAUTOMATIC, tLOGIC,
             tBIT, tSHORTINT, tLONGINT, tBYTE, tSTRINGK, tIMPORT, tTASK,
             tFUNCTION, tLOCALPARAM, tPARAMETER, tCLASS, tVIRTUAL, tPROPERTY,
             tSEQUENCE);
      drop_tokens_until(&state, tSEMI);
      break;
   }
}

static void p_list_of_genvar_identifiers(vlog_node_t mod, vlog_node_t dt)
{
   // genvar_identifier { , genvar_identifier }

   BEGIN("list of genvar identifiers");

   do {
      vlog_node_t v = vlog_new(V_GENVAR_DECL);
      vlog_set_ident(v, p_identifier());
      vlog_set_type(v, dt);
      vlog_set_loc(v, CURRENT_LOC);

      vlog_add_decl(mod, v);

      vlog_symtab_put(symtab, v);
   } while (optional(tCOMMA));
}

static void p_genvar_declaration(vlog_node_t mod)
{
   // genvar list_of_genvar_identifiers ;

   BEGIN("genvar declaration");

   consume(tGENVAR);

   vlog_node_t dt = make_integer_atom_type(DT_INTEGER);
   vlog_set_flags(dt, VLOG_F_SIGNED);

   p_list_of_genvar_identifiers(mod, dt);

   consume(tSEMI);
}

static void p_module_or_generate_item_declaration(vlog_node_t mod)
{
   // package_or_generate_item_declaration | genvar_declaration
   //   | clocking_declaration | default clocking clocking_identifier ;
   //   | default disable iff expression_or_dist ;

   BEGIN("module or generate item declaration");

   switch (peek()) {
   case tGENVAR:
      p_genvar_declaration(mod);
      break;
   case tCLOCKING:
      p_clocking_declaration();
      break;
   case tDEFAULT:
      if (scan_clocking_declaration())
         p_clocking_declaration();
      else
         p_default_disable();
      break;
   default:
      p_package_or_generate_item_declaration(mod);
      break;
   }
}

static void begin_generate_construct(void)
{
   // The generate constructs in a scope are numbered from one and the
   // number is the name of the blocks without a label: see 1800-2023
   // section 27.6

   genblk_name = vlog_symtab_block_name(symtab, ++genblk_count);
}

static void p_generate_item(vlog_node_t parent)
{
   // module_or_generate_item | interface_or_generate_item
   //   | checker_or_generate_item

   BEGIN("generate item");

   if (peek() == tBEGIN) {
      // A bare "begin [ : name ] ... end" directly inside a generate
      // block or region is a generate block in IEEE 1364-2001 (removed in
      // 1364-2005); Xilinx simulation models use it and other simulators
      // accept it.  There is no new scope without a name.
      if (peek_nth(2) == tCOLON)
         vlog_add_stmt(parent, p_generate_block(false));
      else {
         consume(tBEGIN);

         while (not_at_token(tEND))
            p_generate_item(parent);

         consume(tEND);

         if (optional(tCOLON)) {
            p_identifier();
            parse_error(&state.last_loc, "block does not have a label");
         }
      }

      return;
   }

   p_module_or_generate_item(parent);
}

static void put_generate_blocks(vlog_node_t v, vlog_node_t group)
{
   // The branches of a conditional construct may have the same name, see
   // 1800-2023 section 27.5

   const int nconds = vlog_conds(v);
   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);
      if (vlog_stmts(c) == 0)
         continue;

      vlog_node_t s = vlog_stmt(c, 0);
      if (vlog_kind(s) == V_IF_GENERATE)
         put_generate_blocks(s, group);   // Belongs to the same construct
      else
         vlog_symtab_put_block(symtab, s, group);
   }
}

static void missing_diag_cb(diag_t *d, void *context)
{
   // Every error after the first member that was not found may be a
   // consequence of it

   if (missing_member != NULL && missing_member->text != NULL)
      diag_suppress(d, true);
}

static vlog_node_t replace_generate_block(vlog_node_t b, vlog_missing_t *m)
{
   // The block refers to a member of a structure that does not exist: this
   // is allowed if the block is not selected so only report an error when
   // it is elaborated, see 1800-2023 section 27.5

   vlog_node_t text = vlog_new(V_STRING);
   vlog_set_loc(text, &(m->loc));
   vlog_set_number(text, number_from_string(m->text, strlen(m->text)));

   vlog_node_t call = vlog_new(V_SYS_TCALL);
   vlog_set_loc(call, &(m->loc));
   vlog_set_ident(call, ident_new("$error"));
   vlog_add_param(call, text);

   vlog_node_t new = vlog_new(V_GEN_BLOCK);
   vlog_set_loc(new, vlog_loc(b));
   vlog_set_ident(new, vlog_ident(b));
   vlog_add_stmt(new, call);

   return new;
}

static vlog_node_t p_conditional_block(void)
{
   // generate_block

   if (peek() == tIF || peek() == tCASE)
      return p_generate_block(true);

   vlog_missing_t missing = { .loc = LOC_INVALID };
   vlog_missing_t *save = vlog_symtab_defer_missing(symtab, &missing);
   missing_member = &missing;

   const bool save_syntax_error = syntax_error;
   syntax_error = false;

   if (save == NULL)
      diag_add_hint_fn(missing_diag_cb, NULL);

   vlog_node_t b = p_generate_block(true);

   if (save == NULL)
      diag_remove_hint_fn(missing_diag_cb, NULL);

   vlog_symtab_defer_missing(symtab, save);
   missing_member = save;

   if (missing.text != NULL) {
      if (syntax_error)
         error_at(&missing.loc, "%s", missing.text);

      b = replace_generate_block(b, &missing);
      free(missing.text);
   }

   syntax_error |= save_syntax_error;
   return b;
}

static vlog_node_t p_generate_block(bool conditional)
{
   // generate_item
   //   | [ generate_block_identifier : ] begin [ : generate_block_identifier ]
   //         { generate_item } end [ : generate_block_identifier ]

   BEGIN("generate block");

   if (conditional && (peek() == tIF || peek() == tCASE)) {
      // The blocks of a directly nested conditional construct belong to
      // the outer construct: see 1800-2023 section 27.5
      return p_conditional_generate_construct();
   }

   vlog_node_t b = vlog_new(V_GEN_BLOCK);

   const unsigned save_count = genblk_count;

   if (peek() == tBEGIN || (peek() == tID && peek_nth(2) == tCOLON)) {
      ident_t label = NULL;
      if (peek() == tID) {
         vlog_set_ident(b, (label = p_identifier()));
         consume(tCOLON);
      }

      consume(tBEGIN);

      if (optional(tCOLON)) {
         ident_t name = p_identifier();
         if (label != NULL)    // 1800-2023 section 9.3.5
            parse_error(&state.last_loc, "cannot specify both a label and a "
                        "name for the same block");
         else
            vlog_set_ident(b, (label = name));
      }

      if (!vlog_has_ident(b))
         vlog_set_ident(b, genblk_name);

      ident_t save_name = genblk_name;
      genblk_count = 0;

      vlog_symtab_push(symtab, b);

      const unsigned first_item = check_items.count;

      while (not_at_token(tEND))
         p_generate_item(b);

      end_class_scope();
      process_checks(first_item);
      vlog_symtab_pop(symtab);

      genblk_name = save_name;

      consume(tEND);

      if (optional(tCOLON)) {
         ident_t name = p_identifier();
         if (label == NULL)
            parse_error(&state.last_loc, "block does not have a label");
         else if (name != label)
            parse_error(&state.last_loc, "%pQ does not match label %pQ",
                        name, label);
      }
   }
   else {
      vlog_set_ident(b, genblk_name);

      ident_t save_name = genblk_name;
      genblk_count = 0;

      vlog_symtab_push(symtab, b);

      const unsigned first_item = check_items.count;
      p_generate_item(b);
      process_checks(first_item);

      vlog_symtab_pop(symtab);

      genblk_name = save_name;
   }

   genblk_count = save_count;

   vlog_set_loc(b, CURRENT_LOC);
   return b;
}

static vlog_node_t p_if_generate_construct(void)
{
   // if ( constant_expression ) generate_block
   //   { else if ( constant_expression ) generate_block }
   //   [ else generate_block ]

   BEGIN("if generate construct");

   vlog_node_t v = vlog_new(V_IF_GENERATE);

   consume(tIF);
   consume(tLPAREN);

   vlog_node_t c0 = vlog_new(V_COND);
   vlog_set_value(c0, p_constant_expression());

   consume(tRPAREN);

   vlog_set_loc(c0, CURRENT_LOC);
   vlog_add_stmt(c0, p_conditional_block());

   vlog_add_cond(v, c0);

   while (optional(tELSE)) {
      if (peek() == tIF) {
         // else if ( constant_expression ) generate_block
         consume(tIF);
         consume(tLPAREN);

         vlog_node_t cn = vlog_new(V_COND);
         vlog_set_value(cn, p_constant_expression());

         consume(tRPAREN);

         vlog_set_loc(cn, CURRENT_LOC);
         vlog_add_stmt(cn, p_conditional_block());

         vlog_add_cond(v, cn);
      }
      else {
         // else generate_block (no condition = default branch)
         vlog_node_t ce = vlog_new(V_COND);
         vlog_set_loc(ce, &state.last_loc);
         vlog_add_stmt(ce, p_conditional_block());

         vlog_add_cond(v, ce);
         break;
      }
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_case_generate_construct(void)
{
   // case ( constant_expression )
   //   case_generate_item { case_generate_item } endcase
   //
   // Lowered to V_IF_GENERATE with equality comparisons so the existing
   // simplifier and elaborator handle it without a new node kind.

   BEGIN("case generate construct");

   consume(tCASE);
   consume(tLPAREN);

   vlog_node_t selector = NULL, type = NULL;
   if (peek() == tTYPE && peek_after_type_reference() == tRPAREN)
      type = p_type_reference();
   else
      selector = p_constant_expression();

   consume(tRPAREN);

   vlog_node_t v = vlog_new(V_IF_GENERATE);

   while (not_at_token(tENDCASE)) {
      vlog_node_t cn = vlog_new(V_COND);

      if (optional(tDEFAULT)) {
         // default branch: no condition (like else)
         optional(tCOLON);
      }
      else {
         // case_generate_item: constant_expression { , constant_expression }
         //   : generate_block
         // Build equality comparison: selector == label
         // For multiple labels, OR them: (sel == l1) || (sel == l2)
         vlog_node_t cond = NULL;
         do {
            vlog_node_t eq;
            if (type != NULL)
               eq = make_type_match(type, p_type_reference(), false);
            else {
               eq = vlog_new(V_BINARY);
               vlog_set_subkind(eq, V_BINARY_LOG_EQ);
               vlog_set_left(eq, selector);
               vlog_set_right(eq, p_constant_expression());
               vlog_set_loc(eq, CURRENT_LOC);
            }

            if (cond == NULL) {
               cond = eq;
            }
            else {
               vlog_node_t lor = vlog_new(V_BINARY);
               vlog_set_subkind(lor, V_BINARY_LOG_OR);
               vlog_set_left(lor, cond);
               vlog_set_right(lor, eq);
               vlog_set_loc(lor, CURRENT_LOC);
               cond = lor;
            }
         } while (optional(tCOMMA));

         consume(tCOLON);
         vlog_set_value(cn, cond);
      }

      vlog_set_loc(cn, CURRENT_LOC);
      vlog_add_stmt(cn, p_conditional_block());
      vlog_add_cond(v, cn);
   }

   consume(tENDCASE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_conditional_generate_construct(void)
{
   // if_generate_construct | case_generate_construct

   BEGIN("conditional generate construct");

   switch (peek()) {
   case tIF:
      return p_if_generate_construct();
   case tCASE:
      return p_case_generate_construct();
   default:
      should_not_reach_here();
   }
}

static vlog_node_t p_genvar_initialization(vlog_node_t *var)
{
   // [ genvar ] genvar_identifier = constant_expression

   BEGIN("genvar initialization");

   ident_t id;
   if (optional(tGENVAR)) {
      vlog_node_t dt = make_integer_atom_type(DT_INTEGER);
      vlog_set_flags(dt, VLOG_F_SIGNED);

      *var = vlog_new(V_GENVAR_DECL);
      vlog_set_ident(*var, (id = p_identifier()));
      vlog_set_type(*var, dt);
      vlog_set_loc(*var, &state.last_loc);

      vlog_symtab_put(symtab, *var);
   }
   else
      id = p_identifier();

   vlog_node_t v = vlog_new(V_FOR_INIT);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_ident(ref, id);
   vlog_set_loc(ref, &state.last_loc);

   vlog_symtab_lookup(symtab, ref);

   if (vlog_has_ref(ref) && vlog_kind(vlog_ref(ref)) != V_GENVAR_DECL) {
      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(ref));
      diag_printf(d, "the variable of a loop generate construct must be a "
                  "genvar but %pQ is not", id);
      diag_hint(d, vlog_loc(vlog_ref(ref)), "%pQ declared here", id);
      diag_emit(d);
   }

   consume(tEQ);

   vlog_node_t a = vlog_new(V_BASSIGN);
   vlog_set_target(a, ref);
   vlog_set_value(a, p_constant_expression());
   vlog_set_loc(a, CURRENT_LOC);

   vlog_add_stmt(v, a);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_genvar_iteration(void)
{
   // genvar_identifier assignment_operator genvar_expression
   //   | inc_or_dec_operator genvar_identifier
   //   | genvar_identifier inc_or_dec_operator

   BEGIN("genvar iteration");

   vlog_node_t v = vlog_new(V_FOR_STEP);

   vlog_node_t prefix = NULL;
   if (scan(tPLUSPLUS, tMINUSMINUS)) {
      prefix = vlog_new(V_PREFIX);
      vlog_set_subkind(prefix, p_inc_or_dec_operator());
   }

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_ident(ref, p_identifier());
   vlog_set_loc(ref, &state.last_loc);

   vlog_symtab_lookup(symtab, ref);

   if (prefix != NULL) {
      vlog_set_target(prefix, ref);

      vlog_add_stmt(v, prefix);
   }
   else if (scan(tPLUSEQ, tMINUSEQ, tTIMESEQ, tDIVEQ, tPERCENTEQ, tAMPEQ,
                 tBAREQ, tCARETEQ, tLSLEQ, tLSREQ, tASLEQ, tASREQ))
      vlog_add_stmt(v, p_operator_assignment(ref));
   else if (optional(tEQ)) {
      vlog_node_t a = vlog_new(V_BASSIGN);
      vlog_set_target(a, ref);
      vlog_set_value(a, p_constant_expression());

      vlog_add_stmt(v, a);
   }
   else {
      vlog_node_t a = vlog_new(V_POSTFIX);
      vlog_set_subkind(a, p_inc_or_dec_operator());
      vlog_set_target(a, ref);

      vlog_add_stmt(v, a);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

typedef struct _loop_genvar {
   struct _loop_genvar *outer;
   vlog_node_t          decl;
} loop_genvar_t;

static void p_loop_generate_construct(vlog_node_t parent)
{
   // for ( genvar_initialization ; genvar_expression ; genvar_iteration )
   //   generate_block

   BEGIN("loop generate construct");

   consume(tFOR);
   consume(tLPAREN);

   vlog_node_t v = vlog_new(V_FOR_GENERATE);

   begin_generate_construct();

   vlog_symtab_push(symtab, NULL);

   vlog_node_t var = NULL;
   vlog_set_left(v, p_genvar_initialization(&var));

   static loop_genvar_t *loops = NULL;

   loop_genvar_t this = { .outer = loops };
   vlog_node_t init = vlog_left(v);
   if (vlog_stmts(init) > 0) {
      vlog_node_t target = vlog_target(vlog_stmt(init, 0));
      if (vlog_has_ref(target))
         this.decl = vlog_ref(target);
   }

   // See 1800-2023 section 27.4
   for (loop_genvar_t *it = loops; it != NULL; it = it->outer) {
      if (this.decl != NULL && it->decl == this.decl) {
         parse_error(CURRENT_LOC, "genvar %pQ is already used by an enclosing "
                     "loop", vlog_ident(this.decl));
         break;
      }
   }

   loops = &this;

   consume(tSEMI);

   vlog_set_value(v, p_constant_expression());

   consume(tSEMI);

   vlog_set_right(v, p_genvar_iteration());

   vlog_node_t step = vlog_target(vlog_stmt(vlog_right(v), 0));
   if (this.decl != NULL && vlog_has_ref(step)
       && vlog_ref(step) != this.decl)
      parse_error(vlog_loc(step), "the iteration of a loop generate construct "
                  "must change genvar %pQ", vlog_ident(this.decl));

   consume(tRPAREN);

   vlog_node_t b = p_generate_block(false);
   vlog_add_stmt(v, b);

   loops = this.outer;

   vlog_symtab_pop(symtab);
   vlog_symtab_put_block(symtab, b, v);

   vlog_set_loc(v, CURRENT_LOC);
   vlog_add_stmt(parent, v);

   if (var != NULL) {
      // Genvar must be allocated in parent context
      ident_t prefixed = ident_prefix(vlog_ident(b), vlog_ident(var), '.');
      vlog_set_ident(var, prefixed);
      vlog_add_decl(parent, var);
   }
}

static void p_action_block(vlog_node_t parent)
{
   // statement_or_null | [ statement ] else statement_or_null

   BEGIN("action block");

   vlog_node_t then =  NULL;
   if (peek() != tELSE) {
      then = p_statement_or_null();
      if (then != NULL) {
         vlog_node_t c0 = vlog_new(V_COND);
         vlog_add_stmt(c0, then);

         vlog_add_cond(parent, c0);
      }
   }

   if (optional(tELSE)) {
      if (then == NULL) {
         vlog_node_t c0 = vlog_new(V_COND);
         vlog_add_cond(parent, c0);
      }

      vlog_node_t c1 = vlog_new(V_COND);
      vlog_add_cond(parent, c1);

      vlog_node_t stmt = p_statement_or_null();
      if (stmt != NULL)
         vlog_add_stmt(c1, stmt);
   }
}

static void p_concurrent_assertion_item(vlog_node_t mod)
{
   // [ block_identifier : ] concurrent_assertion_statement
   //    | checker_instantiation

   BEGIN("concurrent assertion item");

   ident_t label = NULL;
   if (optional(tID)) {
      label = state.last_lval.ident;
      consume(tCOLON);
   }

   if (peek_nth(2) == tHASH || peek_nth(2) == tFINAL) {
      // The same as in an always_comb procedure, see 1800-2023 section
      // 16.4.3
      vlog_node_t v = vlog_new(V_ALWAYS);
      vlog_set_subkind(v, V_ALWAYS_COMB);
      vlog_set_ident(v, label ?: default_label("assert"));
      vlog_add_stmt(v, p_immediate_assertion_statement());
      vlog_set_loc(v, CURRENT_LOC);
      vlog_add_stmt(mod, v);
   }
   else
      p_concurrent_assertion_statement(label, mod, NULL);
}

static void p_assertion_item(vlog_node_t mod)
{
   // concurrent_assertion_item | deferred_immediate_assertion_item

   BEGIN("assertion item");

   p_concurrent_assertion_item(mod);
}

static vlog_node_t p_elaboration_system_task(void)
{
   // $fatal [ ( finish_number [ , list_of_arguments ] ) ] ;
   //   | $error [ ( [ list_of_arguments ] ) ] ;
   //   | $warning [ ( [ list_of_arguments ] ) ] ;
   //   | $info [ ( [ list_of_arguments ] ) ] ;

   BEGIN("elaboration system task");

   vlog_node_t v = p_system_tf_call(V_SYS_TCALL);

   ident_t id = vlog_ident(v);
   if (!icmp(id, "$fatal") && !icmp(id, "$error") && !icmp(id, "$warning")
       && !icmp(id, "$info"))
      parse_error(vlog_loc(v), "system task %pQ cannot be called outside of a "
                  "procedure", id);

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_module_common_item(vlog_node_t mod)
{
   // module_or_generate_item_declaration
   //   | interface_instantiation | program_instantiation
   //   | assertion_item | bind_directive | continuous_assign
   //   | net_alias | initial_construct | final_construct
   //   | always_construct | loop_generate_construct
   //   | conditional_generate_construct | elaboration_system_task

   BEGIN("module common item");

   switch (peek()) {
   case tALWAYS:
   case tALWAYSCOMB:
   case tALWAYSFF:
   case tALWAYSLATCH:
      vlog_add_stmt(mod, p_always_construct());
      break;
   case tINITIAL:
      vlog_add_stmt(mod, p_initial_construct());
      break;
   case tWIRE:
   case tUWIRE:
   case tSUPPLY0:
   case tSUPPLY1:
   case tTRI:
   case tTRI0:
   case tTRI1:
   case tTRIAND:
   case tTRIOR:
   case tTRIREG:
   case tWAND:
   case tWOR:
   case tINTERCONNECT:
   case tREG:
   case tSTRUCT:
   case tUNION:
   case tTYPEDEF:
   case tENUM:
   case tSVINT:
   case tINTEGER:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tTIME:
   case tTASK:
   case tCLASS:
   case tVIRTUAL:
   case tFUNCTION:
   case tLOCALPARAM:
   case tPARAMETER:
   case tEVENT:
   case tGENVAR:
   case tVAR:
   case tCONST:
   case tSTATIC:
   case tAUTOMATIC:
   case tLOGIC:
   case tBIT:
   case tSHORTINT:
   case tLONGINT:
   case tBYTE:
   case tSTRINGK:
   case tCHANDLE:
   case tTYPE:
   case tIMPORT:
   case tEXPORT:
   case tPROPERTY:
   case tSEQUENCE:
   case tDEFAULT:
   case tCLOCKING:
      p_module_or_generate_item_declaration(mod);
      break;
   case tASSIGN:
      p_continuous_assign(mod);
      break;
   case tFOR:
      p_loop_generate_construct(mod);
      break;
   case tIF:
   case tCASE:
      {
         begin_generate_construct();

         vlog_node_t v = p_conditional_generate_construct();
         put_generate_blocks(v, v);
         vlog_add_stmt(mod, v);
      }
      break;
   case tFINAL:
      vlog_add_stmt(mod, p_final_construct());
      break;
   case tASSERT:
   case tASSUME:
   case tCOVER:
   case tRESTRICT:
      p_assertion_item(mod);
      break;
   case tSYSTASK:
      vlog_add_stmt(mod, p_elaboration_system_task());
      break;
   case tID:
      {
         bool is_assert = false;
         if (peek_nth(2) == tCOLON) {
            const token_t tok3 = peek_nth(3);
            is_assert = tok3 == tASSERT || tok3 == tASSUME || tok3 == tCOVER
               || tok3 == tRESTRICT;
         }

         if (is_assert)
            p_assertion_item(mod);
         else
            p_module_or_generate_item_declaration(mod);
      }
      break;
   default:
      one_of(tALWAYS, tALWAYSCOMB, tALWAYSFF, tALWAYSLATCH, tWIRE, tUWIRE,
             tSUPPLY0, tSUPPLY1, tTRI, tTRI0, tTRI1, tTRIAND, tTRIOR, tTRIREG,
             tWAND, tWOR, tINTERCONNECT, tREG, tSTRUCT, tUNION, tTYPEDEF, tENUM,
             tSVINT, tINTEGER, tSVREAL, tSHORTREAL, tREALTIME, tTIME, tTASK,
             tFUNCTION, tPARAMETER, tLOCALPARAM, tEVENT, tID, tGENVAR, tVAR,
             tLOGIC, tBIT, tSHORTINT, tLONGINT, tBYTE, tSTRINGK, tIMPORT,
             tASSIGN, tFOR, tIF, tCASE, tFINAL, tASSERT, tASSUME, tCOVER,
             tRESTRICT, tPROPERTY, tSEQUENCE, tDEFAULT, tCLOCKING, tSYSTASK);
      drop_tokens_until(&state, tSEMI);
   }
}

static vlog_strength_t p_strength0(void)
{
   // supply0 | strong0 | pull0 | weak0

   BEGIN("strength0");

   switch (one_of(tSUPPLY0, tSTRONG0, tPULL0, tWEAK0)) {
   default:
   case tSUPPLY0: return V_STRENGTH_SUPPLY;
   case tSTRONG0: return V_STRENGTH_STRONG;
   case tPULL0:   return V_STRENGTH_PULL;
   case tWEAK0:   return V_STRENGTH_WEAK;
   }
}

static vlog_strength_t p_strength1(void)
{
   // supply1 | strong1 | pull1 | weak1

   BEGIN("strength1");

   switch (one_of(tSUPPLY1, tSTRONG1, tPULL1, tWEAK1)) {
   default:
   case tSUPPLY1: return V_STRENGTH_SUPPLY;
   case tSTRONG1: return V_STRENGTH_STRONG;
   case tPULL1:   return V_STRENGTH_PULL;
   case tWEAK1:   return V_STRENGTH_WEAK;
   }
}

static vlog_node_t p_pulldown_strength(void)
{
   // ( strength0 , strength1 ) | ( strength1 , strength0 ) | ( strength0 )

   BEGIN("pulldown strength");

   consume(tLPAREN);

   vlog_strength_t s0, s1;
   switch (peek()) {
   case tSUPPLY1:
   case tSTRONG1:
   case tPULL1:
   case tWEAK1:
      s1 = p_strength1();
      consume(tCOMMA);
      s0 = p_strength0();
      break;
   default:
      s0 = s1 = p_strength0();
      if (optional(tCOMMA))
         s1 = p_strength1();
      break;
   }

   consume(tRPAREN);

   vlog_node_t v = vlog_new(V_STRENGTH);
   vlog_set_subkind(v, MAKE_STRENGTH(s0, s1));
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_pullup_strength(void)
{
   // ( strength0 , strength1 ) | ( strength1 , strength0 ) | ( strength1 )

   BEGIN("pullup strength");

   consume(tLPAREN);

   vlog_strength_t s0, s1;
   switch (peek()) {
   case tSUPPLY0:
   case tSTRONG0:
   case tPULL0:
   case tWEAK0:
      s0 = p_strength0();
      consume(tCOMMA);
      s1 = p_strength1();
      break;
   default:
      s1 = s0 = p_strength1();
      if (optional(tCOMMA))
         s0 = p_strength0();
      break;
   }

   consume(tRPAREN);

   vlog_node_t v = vlog_new(V_STRENGTH);
   vlog_set_subkind(v, MAKE_STRENGTH(s0, s1));
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_pull_gate_instance(vlog_gate_kind_t kind, vlog_node_t st)
{
   // [ name_of_instance ] ( output_terminal )

   BEGIN("pull gate instance");

   vlog_node_t v = vlog_new(V_GATE_INST);
   vlog_set_subkind(v, kind);
   vlog_add_param(v, st);

   if (peek() == tID) {
      vlog_set_ident(v, p_identifier());
      vlog_set_loc(v, &state.last_loc);
      vlog_symtab_put(symtab, v);

      if (peek() == tLSQUARE)
         vlog_add_range(v, p_unpacked_dimension());
   }
   else
      vlog_set_ident(v, default_label("gate"));

   consume(tLPAREN);

   vlog_symtab_set_implicit(symtab, implicit_kind);

   vlog_set_target(v, p_driven_net());

   vlog_symtab_set_implicit(symtab, V_NET_NONE);

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_n_terminal_gate_instance(vlog_gate_kind_t kind,
                                              vlog_node_t st)
{
   // [ name_of_instance ] ( output_terminal , input_terminal
   //     { , input_terminal } )
   //   | [ name_of_instance ] ( output_terminal { , output_terminal } ,
   //     input_terminal )

   BEGIN("N-terminal gate instance");

   vlog_node_t v = vlog_new(V_GATE_INST);
   vlog_set_subkind(v, kind);
   vlog_add_param(v, st);

   if (peek() == tID) {
      vlog_set_ident(v, p_identifier());
      vlog_set_loc(v, &state.last_loc);
      vlog_symtab_put(symtab, v);

      if (peek() == tLSQUARE)
         vlog_add_range(v, p_unpacked_dimension());
   }
   else
      vlog_set_ident(v, default_label("gate"));

   consume(tLPAREN);

   vlog_symtab_set_implicit(symtab, implicit_kind);

   vlog_set_target(v, p_driven_net());

   consume(tCOMMA);

   do {
      vlog_add_param(v, p_expression());
   } while (optional(tCOMMA));

   vlog_symtab_set_implicit(symtab, V_NET_NONE);

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_enable_gate_instance(vlog_gate_kind_t kind,
                                          vlog_node_t st)
{
   // [ name_of_instance ] ( output_terminal , input_terminal ,
   //     enable_terminal )

   BEGIN("enable gate instance");

   vlog_node_t v = vlog_new(V_GATE_INST);
   vlog_set_subkind(v, kind);
   vlog_add_param(v, st);

   if (peek() == tID) {
      vlog_set_ident(v, p_identifier());
      vlog_set_loc(v, &state.last_loc);
      vlog_symtab_put(symtab, v);

      if (peek() == tLSQUARE)
         vlog_add_range(v, p_unpacked_dimension());
   }
   else
      vlog_set_ident(v, default_label("gate"));

   consume(tLPAREN);

   vlog_symtab_set_implicit(symtab, implicit_kind);

   vlog_set_target(v, p_driven_net());

   consume(tCOMMA);

   vlog_add_param(v, p_expression());

   consume(tCOMMA);

   vlog_add_param(v, p_expression());

   if (kind == V_GATE_NMOS || kind == V_GATE_RNMOS) {
      // Second control input of a CMOS switch
      if (optional(tCOMMA))
         vlog_add_param(v, p_expression());
   }

   vlog_symtab_set_implicit(symtab, V_NET_NONE);

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_pass_switch_instance(vlog_gate_kind_t kind)
{
   // [ name_of_instance ] ( inout_terminal , inout_terminal )

   BEGIN("pass switch instance");

   vlog_node_t v = vlog_new(V_GATE_INST);
   vlog_set_subkind(v, kind);

   if (peek() == tID) {
      vlog_set_ident(v, p_identifier());
      vlog_set_loc(v, &state.last_loc);
      vlog_symtab_put(symtab, v);

      if (peek() == tLSQUARE)
         vlog_add_range(v, p_unpacked_dimension());
   }
   else
      vlog_set_ident(v, default_label("gate"));

   consume(tLPAREN);

   vlog_symtab_set_implicit(symtab, implicit_kind);

   vlog_set_target(v, p_net_lvalue());

   consume(tCOMMA);

   vlog_add_param(v, p_net_lvalue());

   vlog_symtab_set_implicit(symtab, V_NET_NONE);

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t add_switch_delay(vlog_node_t mod, vlog_node_t v,
                                    vlog_node_t enable, vlog_node_t delay)
{
   // The control input of the switch is a new net with the delays to close
   // and to open the switch

   if (vlog_ranges(v) > 0) {
      parse_error(vlog_loc(v), "sorry, delays of an array of bidirectional "
                  "switches are not supported");
      return enable;
   }

   vlog_node_t net = vlog_new(V_NET_DECL);
   vlog_set_subkind(net, V_NET_WIRE);
   vlog_set_ident(net, ident_prefix(vlog_ident(v), ident_new("enable"), '#'));
   vlog_set_type(net, logic_type());
   vlog_set_loc(net, vlog_loc(enable));
   vlog_add_decl(mod, net);

   vlog_node_t target = vlog_new(V_REF);
   vlog_set_ident(target, vlog_ident(net));
   vlog_set_ref(target, net);
   vlog_set_loc(target, vlog_loc(enable));

   vlog_node_t value = enable;
   switch (vlog_subkind(v)) {
   case V_GATE_TRANIF0:
   case V_GATE_RTRANIF0:
      value = vlog_new(V_UNARY);
      vlog_set_subkind(value, V_UNARY_BITNEG);
      vlog_set_value(value, enable);
      vlog_set_loc(value, vlog_loc(enable));

      vlog_set_subkind(v, vlog_subkind(v) == V_GATE_TRANIF0
                       ? V_GATE_TRANIF1 : V_GATE_RTRANIF1);
      break;
   default:
      break;
   }

   vlog_node_t a = vlog_new(V_ASSIGN);
   vlog_set_ident(a, ident_prefix(vlog_ident(v), ident_new("delay"), '#'));
   vlog_set_target(a, target);
   vlog_set_value(a, value);
   vlog_set_delay(a, delay);
   vlog_set_loc(a, vlog_loc(enable));
   vlog_add_stmt(mod, a);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_ident(ref, vlog_ident(net));
   vlog_set_ref(ref, net);
   vlog_set_loc(ref, vlog_loc(enable));
   return ref;
}

static vlog_node_t p_pass_enable_switch_instance(vlog_node_t mod,
                                                 vlog_gate_kind_t kind,
                                                 vlog_node_t delay)
{
   // [ name_of_instance ] ( inout_terminal , inout_terminal ,
   //     enable_terminal )

   BEGIN("pass enable switch instance");

   vlog_node_t v = vlog_new(V_GATE_INST);
   vlog_set_subkind(v, kind);

   if (peek() == tID) {
      vlog_set_ident(v, p_identifier());
      vlog_set_loc(v, &state.last_loc);
      vlog_symtab_put(symtab, v);

      if (peek() == tLSQUARE)
         vlog_add_range(v, p_unpacked_dimension());
   }
   else
      vlog_set_ident(v, default_label("gate"));

   consume(tLPAREN);

   vlog_symtab_set_implicit(symtab, implicit_kind);

   vlog_set_target(v, p_net_lvalue());

   consume(tCOMMA);

   vlog_add_param(v, p_net_lvalue());

   consume(tCOMMA);

   vlog_node_t enable = p_expression();
   if (delay != NULL)
      enable = add_switch_delay(mod, v, enable, delay);

   vlog_add_param(v, enable);

   vlog_symtab_set_implicit(symtab, V_NET_NONE);

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void add_output_terminals(vlog_node_t mod, vlog_node_t g)
{
   // Only the last terminal of these gates is an input: add a gate for each
   // output after the first, see 1800-2023 section 28.5

   const int nparams = vlog_params(g);
   for (int i = 1; i < nparams - 1; i++) {
      vlog_node_t v = vlog_new(V_GATE_INST);
      vlog_set_loc(v, vlog_loc(g));
      vlog_set_ident(v, ident_sprintf("%s#%d", istr(vlog_ident(g)), i));
      vlog_set_subkind(v, vlog_subkind(g));
      vlog_set_target(v, vlog_param(g, i));
      vlog_add_param(v, vlog_param(g, 0));
      vlog_add_param(v, vlog_param(g, nparams - 1));

      if (vlog_has_delay(g))
         vlog_set_delay(v, vlog_delay(g));

      if (vlog_ranges(g) > 0)
         vlog_add_range(v, vlog_range(g, 0));

      vlog_add_stmt(mod, v);
   }
}

static void p_gate_instantiation(vlog_node_t mod)
{
   // cmos_switchtype [ delay3 ] cmos_switch_instance
   //     { , cmos_switch_instance } ;
   //  | enable_gatetype [ drive_strength ] [ delay3 ]
   //     enable_gate_instance { , enable_gate_instance } ;
   //  | mos_switchtype [ delay3 ] mos_switch_instance
   //     { , mos_switch_instance } ;
   //  | n_input_gatetype [ drive_strength ] [ delay2 ] n_input_gate_instance
   //     { , n_input_gate_instance } ;
   //  | n_output_gatetype [ drive_strength ] [ delay2 ] n_output_gate_instance
   //     { , n_output_gate_instance } ;
   //  | pass_en_switchtype [ delay2 ] pass_enable_switch_instance
   //     { , pass_enable_switch_instance } ;
   //  | pass_switchtype pass_switch_instance { , pass_switch_instance } ;
   //  | pulldown [ pulldown_strength ] pull_gate_instance
   //     { , pull_gate_instance } ;
   //  | pullup [ pullup_strength ] pull_gate_instance
   //     { , pull_gate_instance } ;

   BEGIN("gate instantiation");

   token_t token = one_of(tPULLDOWN, tPULLUP, tAND, tNAND, tOR, tNOR,
                          tXOR, tXNOR, tNOT, tBUF, tBUFIF0, tBUFIF1,
                          tNOTIF0, tNOTIF1, tTRAN, tRTRAN, tTRANIF0, tTRANIF1,
                          tRTRANIF0, tRTRANIF1);

   switch (token) {
   case tPULLDOWN:
      {
         vlog_node_t st;
         if (peek() == tLPAREN && peek_nth(2) != tID)
            st = p_pulldown_strength();
         else {
            st = vlog_new(V_STRENGTH);
            vlog_set_subkind(st, ST_PULLUP);
         }

         do {
            vlog_node_t g = p_pull_gate_instance(V_GATE_PULLDOWN, st);
            vlog_add_stmt(mod, g);
         } while (optional(tCOMMA));
      }
      break;

   case tPULLUP:
      {
         vlog_node_t st;
         if (peek() == tLPAREN && peek_nth(2) != tID)
            st = p_pullup_strength();
         else {
            st = vlog_new(V_STRENGTH);
            vlog_set_subkind(st, ST_PULLUP);
         }

         do {
            vlog_node_t g = p_pull_gate_instance(V_GATE_PULLUP, st);
            vlog_add_stmt(mod, g);
         } while (optional(tCOMMA));
      }
      break;

   case tAND:
   case tNAND:
   case tOR:
   case tNOR:
   case tXOR:
   case tXNOR:
   case tNOT:
   case tBUF:
      {
         vlog_node_t st;
         if (peek() == tLPAREN && peek_nth(2) != tID)
            st = p_drive_strength();
         else {
            st = vlog_new(V_STRENGTH);
            vlog_set_subkind(st, ST_STRONG);
         }

         const vlog_gate_kind_t kind = get_gate_kind(token);

         vlog_node_t delay = NULL;
         if (peek() == tHASH)
            delay = p_delay2();

         do {
            vlog_node_t g = p_n_terminal_gate_instance(kind, st);
            if (delay != NULL)
               vlog_set_delay(g, delay);

            vlog_add_stmt(mod, g);

            if (kind == V_GATE_BUF || kind == V_GATE_NOT)
               add_output_terminals(mod, g);
         } while (optional(tCOMMA));
      }
      break;

   case tBUFIF0:
   case tBUFIF1:
   case tNOTIF0:
   case tNOTIF1:
      {
         vlog_node_t st;
         if (peek() == tLPAREN && peek_nth(2) != tID)
            st = p_drive_strength();
         else {
            st = vlog_new(V_STRENGTH);
            vlog_set_subkind(st, ST_STRONG);
         }

         vlog_node_t delay = NULL;
         if (peek() == tHASH)
            delay = p_delay3();

         const vlog_gate_kind_t kind = get_gate_kind(token);

         do {
            vlog_node_t g = p_enable_gate_instance(kind, st);
            if (delay != NULL)
               vlog_set_delay(g, delay);

            vlog_add_stmt(mod, g);
         } while (optional(tCOMMA));
      }
      break;

   case tTRAN:
   case tRTRAN:
      {
         const vlog_gate_kind_t kind = get_gate_kind(token);

         do {
            vlog_add_stmt(mod, p_pass_switch_instance(kind));
         } while (optional(tCOMMA));
      }
      break;

   case tTRANIF0:
   case tTRANIF1:
   case tRTRANIF0:
   case tRTRANIF1:
      {
         vlog_node_t delay = NULL;
         if (peek() == tHASH)
            delay = p_delay2();

         const vlog_gate_kind_t kind = get_gate_kind(token);

         do {
            vlog_add_stmt(mod, p_pass_enable_switch_instance(mod, kind,
                                                             delay));
         } while (optional(tCOMMA));
      }
      break;

   default:
      break;
   }

   consume(tSEMI);
}

static vlog_node_t p_module_path_expression(void)
{
   // module_path_primary
   //   | unary_module_path_operator { attribute_instance } module_path_primary
   //   | module_path_expression binary_module_path_operator
   //      { attribute_instance } module_path_expression
   //   | module_path_conditional_expression

   BEGIN("module path expression");

   // TODO: sem should check valid subset
   return p_expression();
}

static vlog_node_t p_path_delay_expression(void)
{
   // constant_expression
   //   | constant_expression : constant_expression : constant_expression

   BEGIN("path delay expression");

   return scale_delay(p_constant_mintypmax_expression());
}

static vlog_node_t p_list_of_path_delay_expressions(void)
{
   // path_delay_expression { , path_delay_expression }

   BEGIN("list of path delay expressions");

   vlog_node_t v = vlog_new(V_DELAY_CONTROL);
   vlog_set_value(v, p_path_delay_expression());

   while (optional(tCOMMA))
      vlog_add_param(v, p_path_delay_expression());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_path_delay_value(void)
{
   // list_of_path_delay_expressions | ( list_of_path_delay_expressions )

   BEGIN("path delay value");

   vlog_node_t v;
   if (optional(tLPAREN)) {
      v = p_list_of_path_delay_expressions();
      consume(tRPAREN);
   }
   else
      v = p_list_of_path_delay_expressions();

   switch (vlog_params(v) + 1) {
   case 1:
   case 2:
   case 3:
   case 6:
   case 12:
      break;
   default:
      parse_error(CURRENT_LOC, "a module path must have one, two, three, six "
                  "or twelve delays but found %d", vlog_params(v) + 1);
   }

   return v;
}

static vlog_node_t p_specify_terminal_descriptor(void)
{
   // identifier [ [ constant_range_expression ] ]

   BEGIN("specify terminal descriptor");

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, p_identifier());
   vlog_set_loc(v, CURRENT_LOC);

   vlog_symtab_lookup(symtab, v);

   return p_index_select(v);
}

static vlog_node_t path_input(vlog_node_t term, vlog_node_t edge)
{
   if (edge == NULL)
      return term;

   vlog_node_t v = vlog_new(V_EVENT);
   vlog_set_subkind(v, vlog_subkind(edge));
   vlog_set_value(v, term);
   vlog_set_loc(v, vlog_loc(term));
   return v;
}

static void p_list_of_path_inputs(vlog_node_t v, vlog_node_t head,
                                  vlog_node_t edge)
{
   // specify_input_terminal_descriptor { , specify_input_terminal_descriptor }

   BEGIN_WITH_HEAD("list of path inputs", head);

   vlog_add_param(v, path_input(head, edge));

   while (optional(tCOMMA))
      vlog_add_param(v, path_input(p_specify_terminal_descriptor(), edge));
}

static void p_list_of_path_outputs(vlog_node_t v)
{
   // specify_output_terminal_descriptor
   //     { , specify_output_terminal_descriptor }

   BEGIN("list of path outputs");

   do {
      vlog_add_stmt(v, p_specify_terminal_descriptor());
   } while (optional(tCOMMA));
}

static void p_polarity_operator(void)
{
   // + | -

   BEGIN("polarity operator");

   (void)one_of(tPLUS, tMINUS);
}

static void p_path_data_source(void)
{
   // [ polarity_operator ] : data_source_expression )

   BEGIN("path data source");

   if (scan(tPLUS, tMINUS)) {
      (void)p_polarity_operator();
      consume(tCOLON);
   }
   else if (scan(tINDEXPOS, tINDEXNEG))
      consume(peek());  // Lexing ambiguity with +: and -:
   else
      consume(tCOLON);

   (void)p_expression();

   consume(tRPAREN);
}

static vlog_node_t p_parallel_path_description(vlog_node_t head)
{
   // ( specify_input_terminal_descriptor [ polarity_operator ]
   //     => specify_output_terminal_descriptor )
   //
   // The edge identifier of an edge sensitive path is optional so there
   // may be a data source too

   EXTEND("parallel path description");

   vlog_node_t v = vlog_new(V_PATH_DECL);
   vlog_set_subkind(v, V_PATH_PARALLEL);

   if (scan(tPLUS, tMINUS))
      (void)p_polarity_operator();

   consume(tASSOC);

   const bool has_source = optional(tLPAREN);

   vlog_add_param(v, path_input(head, NULL));
   vlog_add_stmt(v, p_specify_terminal_descriptor());

   if (has_source)
      p_path_data_source();

   consume(tRPAREN);
   return v;
}

static vlog_node_t p_full_path_description(vlog_node_t head)
{
   // ( list_of_path_inputs [ polarity_operator ] *> list_of_path_outputs )

   EXTEND("full path description");

   vlog_node_t v = vlog_new(V_PATH_DECL);
   vlog_set_subkind(v, V_PATH_FULL);

   p_list_of_path_inputs(v, head, NULL);

   if (scan(tPLUS, tMINUS))
      (void)p_polarity_operator();

   consume(tTIMESGT);

   const bool has_source = optional(tLPAREN);

   p_list_of_path_outputs(v);

   if (has_source)
      p_path_data_source();

   consume(tRPAREN);
   return v;
}

static vlog_node_t p_simple_path_declaration(void)
{
   // parallel_path_description = path_delay_value
   //   | full_path_description = path_delay_value

   BEGIN("simple path declaration");

   // Parse up to the first terminal descriptor to determine which
   // production to use

   consume(tLPAREN);

   vlog_node_t head = p_specify_terminal_descriptor();

   vlog_node_t v;
   if (scan(tCOMMA, tTIMESGT) || peek_nth(2) == tTIMESGT)
      v = p_full_path_description(head);
   else
      v = p_parallel_path_description(head);

   consume(tEQ);

   vlog_set_delay(v, p_path_delay_value());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_edge_identifier(void)
{
   // posedge | negedge | edge

   BEGIN("edge identifier");

   vlog_node_t v = vlog_new(V_EVENT);

   switch (one_of(tPOSEDGE, tNEGEDGE, tEDGE)) {
   case tPOSEDGE:
      vlog_set_subkind(v, V_EVENT_POSEDGE);
      break;
   case tNEGEDGE:
      vlog_set_subkind(v, V_EVENT_NEGEDGE);
      break;
   default:
      vlog_set_subkind(v, V_EVENT_EDGE);
      break;
   }

   return v;
}

static vlog_node_t p_parallel_edge_sensitive_path_description(vlog_node_t head,
                                               vlog_node_t edge)
{
   // ( [ edge_identifier ] specify_input_terminal_descriptor
   //     [ polarity_operator ] => ( specify_output_terminal_descriptor
   //     [ polarity_operator ] : data_source_expression ) )

   EXTEND("parallel edge sensitive path description");

   vlog_node_t v = vlog_new(V_PATH_DECL);
   vlog_set_subkind(v, V_PATH_PARALLEL);

   if (scan(tPLUS, tMINUS))
      (void)p_polarity_operator();

   consume(tASSOC);

   consume(tLPAREN);

   vlog_add_param(v, path_input(head, edge));
   vlog_add_stmt(v, p_specify_terminal_descriptor());

   p_path_data_source();

   consume(tRPAREN);
   return v;
}

static vlog_node_t p_full_edge_sensitive_path_description(vlog_node_t head,
                                               vlog_node_t edge)
{
   // ( [ edge_identifier ] list_of_path_inputs [ polarity_operator ] *>
   //     ( list_of_path_outputs [ polarity_operator ]
   //     : data_source_expression ) )

   EXTEND("full edge sensitive path description");

   vlog_node_t v = vlog_new(V_PATH_DECL);
   vlog_set_subkind(v, V_PATH_FULL);

   p_list_of_path_inputs(v, head, edge);

   if (scan(tPLUS, tMINUS))
      (void)p_polarity_operator();

   consume(tTIMESGT);

   consume(tLPAREN);

   p_list_of_path_outputs(v);

   p_path_data_source();

   consume(tRPAREN);
   return v;
}

static vlog_node_t p_edge_sensitive_path_declaration(void)
{
   // parallel_edge_sensitive_path_description = path_delay_value
   //   | full_edge_sensitive_path_description = path_delay_value

   BEGIN("edge sensitive path declaration");

   // Parse up to the first terminal descriptor to determine which
   // production to use

   consume(tLPAREN);

   vlog_node_t edge = NULL;
   if (scan(tEDGE, tPOSEDGE, tNEGEDGE))
      edge = p_edge_identifier();

   vlog_node_t head = p_specify_terminal_descriptor();

   vlog_node_t v;
   if (scan(tCOMMA, tTIMESGT) || peek_nth(2) == tTIMESGT)
      v = p_full_edge_sensitive_path_description(head, edge);
   else
      v = p_parallel_edge_sensitive_path_description(head, edge);

   consume(tEQ);

   vlog_set_delay(v, p_path_delay_value());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_state_dependent_path_declaration(void)
{
   // if ( module_path_expression ) simple_path_declaration
   //   | if ( module_path_expression ) edge_sensitive_path_declaration
   //   | ifnone simple_path_declaration

   BEGIN("state dependent path declaration");

   vlog_node_t cond;
   if (one_of(tIF, tIFNONE) == tIF) {
      consume(tLPAREN);
      cond = p_module_path_expression();
      consume(tRPAREN);
   }
   else {
      cond = vlog_new(V_EMPTY);
      vlog_set_loc(cond, CURRENT_LOC);
   }

   vlog_node_t v;
   if (peek_nth(2) == tID)
      v = p_simple_path_declaration();
   else {
      // This is invalid for ifnone according to the grammar but is
      // accepted by some simulators and seen in the wild
      v = p_edge_sensitive_path_declaration();
   }

   vlog_set_value(v, cond);
   return v;
}

static vlog_node_t p_path_declaration(void)
{
   // simple_path_declaration ;
   //  | edge_sensitive_path_declaration ;
   //  | state_dependent_path_declaration ;

   BEGIN("path declaration");

   vlog_node_t v = NULL;
   switch (peek()) {
   case tIF:
   case tIFNONE:
      v = p_state_dependent_path_declaration();
      break;
   case tLPAREN:
      switch (peek_nth(2)) {
      case tEDGE:
      case tNEGEDGE:
      case tPOSEDGE:
         v = p_edge_sensitive_path_declaration();
         break;
      default:
         v = p_simple_path_declaration();
         break;
      }
      break;
   default:
      one_of(tIF, tIFNONE);
   }

   consume(tSEMI);
   return v;
}

static vlog_node_t p_timing_check_event_control(void)
{
   // posedge | negedge | edge | edge_control_specifier

   BEGIN("timing check event control");

   vlog_node_t v = vlog_new(V_EVENT);

   if (optional(tPOSEDGE))
      vlog_set_subkind(v, V_EVENT_POSEDGE);
   else if (optional(tNEGEDGE))
      vlog_set_subkind(v, V_EVENT_NEGEDGE);
   else if (optional(tEDGE))
      vlog_set_subkind(v, V_EVENT_EDGE);
   else
      vlog_set_subkind(v, V_EVENT_LEVEL);

   return v;
}

static vlog_node_t p_scalar_timing_check_condition(void)
{
   //    expression
   // | ~ expression
   // | expression == scalar_constant
   // | expression === scalar_constant
   // | expression != scalar_constant
   // | expression !== scalar_constant

   BEGIN("scalar timing check condition")

   return p_expression();
}

static vlog_node_t p_timing_check_condition(void)
{
   //     scalar_timing_check_condition
   // | ( scalar_timing_check_condition )

   BEGIN("timing check condition");

   if (optional(tLPAREN)) {
      vlog_node_t cond = p_scalar_timing_check_condition();
      consume(tRPAREN);
      return cond;
   }
   else
      return p_scalar_timing_check_condition();
}

static vlog_node_t p_timing_check_event(void)
{
   // [ timing_check_event_control ] specify_terminal_descriptor
   //    [ &&& timing_check_condition ]

   BEGIN("timing check event");

   vlog_node_t v = vlog_new(V_TCHECK_EVENT);

   if (scan(tPOSEDGE, tNEGEDGE, tEDGE)) {
      vlog_node_t v_e = p_timing_check_event_control();
      vlog_set_value(v_e, p_specify_terminal_descriptor());
      vlog_set_loc(v_e, CURRENT_LOC);
      vlog_add_param(v, v_e);
   }
   else
      vlog_add_param(v, p_specify_terminal_descriptor());

   if (optional(tTRPLAMP))
      vlog_add_param(v, p_timing_check_condition());

   return v;
}

static vlog_node_t p_controlled_timing_check_event(void)
{
   // timing_check_event_control specify_terminal_descriptor
   //    [ &&& timing_check_condition ]

   BEGIN("controlled timing check event");

   vlog_node_t v = vlog_new(V_TCHECK_EVENT);

   vlog_node_t edge = p_timing_check_event_control();
   vlog_set_value(edge, p_specify_terminal_descriptor());
   vlog_set_loc(edge, CURRENT_LOC);
   vlog_add_param(v, edge);

   if (optional(tTRPLAMP))
      vlog_add_param(v, p_timing_check_condition());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t limit_to_longint(vlog_node_t v)
{
   vlog_node_t type = make_integer_atom_type(DT_LONGINT);
   vlog_set_flags(type, VLOG_F_SIGNED);

   vlog_node_t cast = vlog_new(V_CAST);
   vlog_set_type(cast, type);
   vlog_set_value(cast, v);
   vlog_set_loc(cast, vlog_loc(v));
   return cast;
}

static vlog_node_t check_positive_limit(vlog_node_t v)
{
   // Only the limits of $setuphold and $recrem can be negative

   vlog_node_t n = v;
   bool negative = false;
   for (;;) {
      switch (vlog_kind(n)) {
      case V_CAST:
         n = vlog_value(n);
         continue;
      case V_UNARY:
         if (vlog_subkind(n) == V_UNARY_NEG) {
            negative = !negative;
            n = vlog_value(n);
            continue;
         }
         break;
      case V_BINARY:
         n = vlog_left(n);   // Scaled to the time unit
         continue;
      default:
         break;
      }
      break;
   }

   int64_t value;
   if (vlog_kind(n) == V_NUMBER && vlog_get_const(n, &value)
       && (negative ? value > 0 : value < 0))
      parse_error(vlog_loc(v), "this limit of a timing check cannot be "
                  "negative");

   return v;
}

static vlog_node_t p_timing_check_limit(void)
{
   // expression

   BEGIN("timing check limit");

   // A min:typ:max triple is not in the grammar but is common in
   // vendor simulation models and accepted by other simulators
   vlog_node_t v = p_mintypmax_expression(NULL);
   if (vlog_kind(v) == V_NUMBER)
      return scale_delay(v);

   // The limit may be negative so must be extended with the sign
   if (!may_be_real(v))
      v = limit_to_longint(v);

   return limit_to_longint(scale_delay(v));
}

static vlog_node_t p_notifier(void)
{
   // variable_identifier

   BEGIN("notifier");

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, p_identifier());
   vlog_set_loc(v, CURRENT_LOC);

   vlog_symtab_lookup(symtab, v);
   return v;
}

static vlog_node_t p_setup_or_hold_timing_check(void)
{
   // $setup ( data_event , reference_event , timing_check_limit
   //   [ , [ notifier ] ] ) ;
   //
   // $hold ( reference_event , data_event , timing_check_limit
   //   [ , [ notifier ] ] ) ;

   BEGIN("setup/hold timing check");

   vlog_tcheck_kind_t subkind;
   switch (one_of(tDLRSETUP, tDLRHOLD)) {
   case tDLRSETUP:
      subkind = V_TCHECK_SETUP;
      break;
   default:
      subkind = V_TCHECK_HOLD;
      break;
   }
   consume(tLPAREN);

   vlog_node_t v = vlog_new(V_TCHECK);
   vlog_set_subkind(v, subkind);

   vlog_add_param(v, p_timing_check_event());
   consume(tCOMMA);
   vlog_add_param(v, p_timing_check_event());
   consume(tCOMMA);
   vlog_add_param(v, check_positive_limit(p_timing_check_limit()));

   if (optional(tCOMMA)) {
      if (peek() == tID)
         vlog_add_param(v, p_notifier());
   }

   consume(tRPAREN);
   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);

   return v;
}

static vlog_node_t p_recovery_or_removal_timing_check(void)
{
   // $recovery ( reference_event , data_event , timing_check_limit
   //   [ , [ notifier ] ] ) ;
   //
   // $removal ( reference_event , data_event , timing_check_limit
   //   [ , [ notifier ] ] ) ;

   BEGIN("recovery/removal timing check");

   vlog_tcheck_kind_t subkind;
   switch (one_of(tDLRRECOVERY, tDLRREMOVAL)) {
   case tDLRRECOVERY:
      subkind = V_TCHECK_RECOVERY;
      break;
   default:
      subkind = V_TCHECK_REMOVAL;
      break;
   }
   consume(tLPAREN);

   vlog_node_t v = vlog_new(V_TCHECK);
   vlog_set_subkind(v, subkind);

   vlog_add_param(v, p_timing_check_event());

   consume(tCOMMA);

   vlog_add_param(v, p_timing_check_event());

   consume(tCOMMA);

   vlog_add_param(v, check_positive_limit(p_timing_check_limit()));

   if (optional(tCOMMA)) {
      if (peek() == tID)
         vlog_add_param(v, p_notifier());
   }

   consume(tRPAREN);
   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);

   return v;
}

static vlog_node_t p_width_timing_check(void)
{
   // $width ( controlled_reference_event , timing_check_limit , threshold
   //   [ , [ notifier ] ] ) ;

   BEGIN("width timing check");

   consume(tDLRWIDTH);
   consume(tLPAREN);

   vlog_node_t ref = p_controlled_timing_check_event();

   consume(tCOMMA);

   vlog_node_t limit = check_positive_limit(p_timing_check_limit());
   vlog_node_t threshold = NULL, notifier = NULL;

   // The threshold is often omitted and this is accepted by other
   // simulators
   if (optional(tCOMMA)) {
      threshold = check_positive_limit(
         scale_delay(p_constant_mintypmax_expression()));

      if (optional(tCOMMA)) {
         if (peek() == tID)
            notifier = p_notifier();
      }
   }

   consume(tRPAREN);
   consume(tSEMI);

   // The data event is the opposite edge of the same signal
   vlog_node_t edge1 = vlog_param(ref, 0), edge2 = vlog_new(V_EVENT);

   switch (vlog_subkind(edge1)) {
   case V_EVENT_POSEDGE:
      vlog_set_subkind(edge2, V_EVENT_NEGEDGE);
      break;
   case V_EVENT_NEGEDGE:
      vlog_set_subkind(edge2, V_EVENT_POSEDGE);
      break;
   default:
      return NULL;
   }

   vlog_set_value(edge2, vlog_value(edge1));
   vlog_set_loc(edge2, vlog_loc(edge1));

   vlog_node_t data = vlog_new(V_TCHECK_EVENT);
   vlog_add_param(data, edge2);
   vlog_set_loc(data, vlog_loc(ref));

   if (notifier == NULL) {
      notifier = vlog_new(V_EMPTY);
      vlog_set_loc(notifier, CURRENT_LOC);
   }

   vlog_node_t v = vlog_new(V_TCHECK);
   vlog_set_subkind(v, V_TCHECK_WIDTH);
   vlog_add_param(v, ref);
   vlog_add_param(v, data);
   vlog_add_param(v, limit);
   vlog_add_param(v, notifier);
   if (threshold != NULL)
      vlog_add_param(v, threshold);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t negate_limit(vlog_node_t limit)
{
   vlog_node_t minus = vlog_new(V_UNARY);
   vlog_set_subkind(minus, V_UNARY_NEG);
   vlog_set_value(minus, limit);
   vlog_set_loc(minus, vlog_loc(limit));
   return minus;
}

static bool same_terminal(vlog_node_t a, vlog_node_t b)
{
   const vlog_kind_t kind = vlog_kind(a);
   if (kind != vlog_kind(b))
      return false;

   switch (kind) {
   case V_BIT_SELECT:
      return vlog_params(a) == 1 && vlog_params(b) == 1
         && same_terminal(vlog_value(a), vlog_value(b))
         && vlog_equal_node(vlog_param(a, 0), vlog_param(b, 0));
   case V_PART_SELECT:
      return vlog_subkind(a) == vlog_subkind(b)
         && same_terminal(vlog_value(a), vlog_value(b))
         && vlog_equal_node(vlog_left(a), vlog_left(b))
         && vlog_equal_node(vlog_right(a), vlog_right(b));
   default:
      return vlog_equal_node(a, b);
   }
}

static bool same_limit(vlog_node_t a, vlog_node_t b)
{
   const vlog_kind_t kind = vlog_kind(a);
   if (kind != vlog_kind(b))
      return false;

   switch (kind) {
   case V_CAST:
   case V_MIN_TYP_MAX:
      return same_limit(vlog_value(a), vlog_value(b));
   case V_UNARY:
      return vlog_subkind(a) == vlog_subkind(b)
         && same_limit(vlog_value(a), vlog_value(b));
   case V_BINARY:
      return vlog_subkind(a) == vlog_subkind(b)
         && same_limit(vlog_left(a), vlog_left(b))
         && same_limit(vlog_right(a), vlog_right(b));
   default:
      return vlog_equal_node(a, b);
   }
}

static bool may_be_negative(vlog_node_t limit)
{
   switch (vlog_kind(limit)) {
   case V_NUMBER:
   case V_REAL:
      return false;   // Without a sign
   case V_CAST:
   case V_MIN_TYP_MAX:
      return may_be_negative(vlog_value(limit));
   case V_BINARY:
      return vlog_subkind(limit) != V_BINARY_TIMES
         || may_be_negative(vlog_left(limit))
         || may_be_negative(vlog_right(limit));
   default:
      return true;
   }
}

static vlog_node_t tcheck_source(vlog_node_t event)
{
   vlog_node_t source = vlog_param(event, 0);
   return vlog_kind(source) == V_EVENT ? vlog_value(source) : source;
}

static void add_delayed_limit(vlog_node_t event, vlog_node_t limit,
                              vlog_node_t tcheck)
{
   const tcheck_limit_t new = { tcheck_source(event), limit, tcheck };
   APUSH(delayed_limits, new);
}

static bool same_delayed_limit(const tcheck_limit_t *a,
                               const tcheck_limit_t *b)
{
   return same_terminal(a->source, b->source) && same_limit(a->limit, b->limit);
}

static void p_delayed_data_or_reference(vlog_node_t event)
{
   // terminal_identifier
   //   | terminal_identifier [ constant_mintypmax_expression ]

   BEGIN("delayed data/reference");

   vlog_symtab_set_implicit(symtab, implicit_kind);
   vlog_node_t target = p_net_lvalue();
   vlog_symtab_set_implicit(symtab, V_NET_NONE);

   if (vlog_kind(target) != V_CONCAT && !vlog_is_net(target))
      rule_at(vlog_loc(target), "a delayed signal of a timing check should be "
              "a net");

   for (int i = 0; i < delayed_nets.count; i++) {
      if (same_terminal(vlog_target(delayed_nets.items[i]), target))
         return;   // Used in several timing checks
   }

   // The net has the value of the event with a delay that makes a
   // negative limit positive, see 1800-2023 section 31.9
   vlog_node_t v = vlog_new(V_ASSIGN);
   vlog_set_target(v, target);
   vlog_set_ident(v, default_label("assign"));
   vlog_set_value(v, tcheck_source(event));
   vlog_set_loc(v, CURRENT_LOC);

   APUSH(delayed_nets, v);
}

static void add_delayed_nets(vlog_node_t mod)
{
   // All the delayed nets of a signal have the same delay which is that
   // of the most negative limit in any of the timing checks.  One unit of
   // the time precision is added so events which are exactly this limit
   // apart, and so do not violate the check, have a defined order.

   A(tcheck_limit_t) limits = AINIT;
   for (int i = 0; i < delayed_limits.count; i++) {
      const tcheck_limit_t *it = &(delayed_limits.items[i]);
      bool found = !may_be_negative(it->limit);
      for (int j = 0; !found && j < limits.count; j++)
         found = same_delayed_limit(it, &(limits.items[j]));

      if (!found)
         APUSH(limits, *it);
   }

   for (int i = 0; i < delayed_nets.count; i++) {
      vlog_node_t v = delayed_nets.items[i], source = vlog_value(v);

      vlog_node_t precision = vlog_new(V_NUMBER);
      vlog_set_number(precision, number_from_int(get_time_precision()));
      vlog_set_loc(precision, vlog_loc(v));

      // The limits may be changed by an SDF file
      vlog_add_param(v, precision);
      for (int j = 0; j < delayed_limits.count; j++) {
         const tcheck_limit_t *it = &(delayed_limits.items[j]);
         if (same_terminal(it->source, source))
            vlog_add_param(v, it->tcheck);
      }

      vlog_node_t zero = make_number(0, vlog_loc(v)), value = zero;
      for (int j = limits.count - 1; j >= 0; j--) {
         const tcheck_limit_t *it = &(limits.items[j]);
         if (!same_terminal(it->source, source))
            continue;

         const loc_t *loc = vlog_loc(it->limit);

         // Use this limit if none of those after it is smaller
         vlog_node_t test = make_binary(V_BINARY_LT, it->limit, zero, loc);
         for (int k = j + 1; k < limits.count; k++) {
            const tcheck_limit_t *other = &(limits.items[k]);
            if (same_terminal(other->source, source)) {
               vlog_node_t leq =
                  make_binary(V_BINARY_LEQ, it->limit, other->limit, loc);
               test = make_binary(V_BINARY_LOG_AND, test, leq, loc);
            }
         }

         vlog_node_t cond = vlog_new(V_COND_EXPR);
         vlog_set_value(cond, test);
         vlog_set_left(cond, make_binary(V_BINARY_PLUS,
                                         negate_limit(it->limit),
                                         precision, loc));
         vlog_set_right(cond, value);
         vlog_set_loc(cond, loc);

         value = cond;
      }

      if (value != zero) {
         vlog_node_t delay = vlog_new(V_DELAY_CONTROL);
         vlog_set_value(delay, value);
         vlog_set_loc(delay, vlog_loc(value));

         vlog_set_delay(v, delay);
      }

      vlog_add_stmt(mod, v);
   }

   ACLEAR(limits);
   ACLEAR(delayed_nets);
   ACLEAR(delayed_limits);
}

static vlog_node_t p_period_timing_check(void)
{
   // $period ( controlled_reference_event , timing_check_limit
   //   [ , [ notifier ] ] ) ;

   BEGIN("period timing check");

   consume(tDLRPERIOD);
   consume(tLPAREN);

   vlog_node_t v = vlog_new(V_TCHECK);
   vlog_set_subkind(v, V_TCHECK_PERIOD);

   if (!scan(tPOSEDGE, tNEGEDGE, tEDGE)) {
      (void)peek();
      rule_at(&state.last_loc, "the reference event of $period should have an "
              "edge: every change of the signal is used");
   }

   vlog_node_t ref = p_controlled_timing_check_event();
   vlog_add_param(v, ref);
   vlog_add_param(v, ref);

   consume(tCOMMA);

   vlog_add_param(v, check_positive_limit(p_timing_check_limit()));

   if (optional(tCOMMA)) {
      if (peek() == tID)
         vlog_add_param(v, p_notifier());
   }

   consume(tRPAREN);
   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void add_tcheck_threshold(vlog_node_t v, vlog_node_t threshold)
{
   if (vlog_params(v) == 3) {
      vlog_node_t empty = vlog_new(V_EMPTY);
      vlog_set_loc(empty, vlog_loc(threshold));
      vlog_add_param(v, empty);   // No notifier
   }

   vlog_add_param(v, threshold);
}

static vlog_node_t add_tcheck_condition(vlog_node_t event, vlog_node_t cond)
{
   if (cond == NULL)
      return event;

   if (vlog_params(event) > 1)
      cond = make_binary(V_BINARY_LOG_AND, vlog_param(event, 1), cond,
                         vlog_loc(cond));

   vlog_node_t v = vlog_new(V_TCHECK_EVENT);
   vlog_set_loc(v, vlog_loc(event));
   vlog_add_param(v, vlog_param(event, 0));
   vlog_add_param(v, cond);
   return v;
}

static vlog_node_t p_setuphold_or_recrem_timing_check(vlog_node_t parent)
{
   // $setuphold ( reference_event , data_event , timing_check_limit ,
   //    timing_check_limit [ , [ notifier ] [ , [ timestamp_condition ]
   //    [ , [ timecheck_condition ] [ , [ delayed_reference ]
   //    [ , [ delayed_data ] ] ] ] ] ] ) ;

   BEGIN("setuphold/recrem timing check");

   const bool setuphold = (one_of(tDLRSETUPHOLD, tDLRRECREM) == tDLRSETUPHOLD);
   consume(tLPAREN);

   vlog_node_t ref = p_timing_check_event();

   consume(tCOMMA);

   vlog_node_t data = p_timing_check_event();

   consume(tCOMMA);

   vlog_node_t limit1 = p_timing_check_limit();

   consume(tCOMMA);

   vlog_node_t limit2 = p_timing_check_limit();

   vlog_node_t notifier = NULL, stamp = NULL, check = NULL;
   if (optional(tCOMMA)) {
      if (peek() == tID)
         notifier = p_notifier();

      if (optional(tCOMMA)) {
         if (not_at_token(tCOMMA, tRPAREN))
            stamp = p_mintypmax_expression(NULL);  // timestamp_condition

         if (optional(tCOMMA)) {
            if (not_at_token(tCOMMA, tRPAREN))
               check = p_mintypmax_expression(NULL);  // timecheck_condition

            if (optional(tCOMMA)) {
               if (not_at_token(tCOMMA, tRPAREN))
                  p_delayed_data_or_reference(ref);

               if (optional(tCOMMA)) {
                  if (not_at_token(tCOMMA, tRPAREN))
                     p_delayed_data_or_reference(data);
               }
            }
         }
      }
   }

   consume(tRPAREN);
   consume(tSEMI);

   // Checked as $setup and $hold, or $recovery and $removal, with the
   // same events, see IEEE 1800-2023 section 31.3.3
   vlog_node_t first = vlog_new(V_TCHECK);
   vlog_node_t second = vlog_new(V_TCHECK);

   if (setuphold) {
      vlog_set_subkind(first, V_TCHECK_SETUP);
      vlog_add_param(first, add_tcheck_condition(data, stamp));
      vlog_add_param(first, add_tcheck_condition(ref, check));

      vlog_set_subkind(second, V_TCHECK_HOLD);
      vlog_add_param(second, add_tcheck_condition(ref, stamp));
      vlog_add_param(second, add_tcheck_condition(data, check));
   }
   else {
      vlog_set_subkind(first, V_TCHECK_RECOVERY);
      vlog_add_param(first, add_tcheck_condition(ref, stamp));
      vlog_add_param(first, add_tcheck_condition(data, check));

      vlog_set_subkind(second, V_TCHECK_REMOVAL);
      vlog_add_param(second, add_tcheck_condition(ref, check));
      vlog_add_param(second, add_tcheck_condition(data, stamp));
   }

   vlog_add_param(first, limit1);
   vlog_add_param(second, limit2);

   // The limits before and after the reference event are those of $setup
   // and $hold or of $removal and $recovery
   add_delayed_limit(setuphold ? ref : data, limit1, first);
   add_delayed_limit(setuphold ? data : ref, limit2, second);

   if (notifier != NULL) {
      vlog_add_param(first, notifier);
      vlog_add_param(second, notifier);
   }

   // If one of the limits is negative then the other check does not fail
   // when the events are closer than this limit
   if (vlog_kind(limit2) != V_NUMBER)
      add_tcheck_threshold(first, negate_limit(limit2));
   if (vlog_kind(limit1) != V_NUMBER)
      add_tcheck_threshold(second, negate_limit(limit1));

   vlog_set_loc(first, CURRENT_LOC);
   vlog_set_loc(second, CURRENT_LOC);

   vlog_add_stmt(parent, first);
   return second;
}

static vlog_node_t p_skew_timing_check(void)
{
   // $skew ( reference_event , data_event , timing_check_limit
   //   [ , [ notifier ] ] ) ;

   BEGIN("skew timing check");

   consume(tSYSTASK);
   consume(tLPAREN);

   vlog_node_t v = vlog_new(V_TCHECK);
   vlog_set_subkind(v, V_TCHECK_SKEW);

   vlog_add_param(v, p_timing_check_event());
   consume(tCOMMA);
   vlog_add_param(v, p_timing_check_event());
   consume(tCOMMA);
   vlog_add_param(v, check_positive_limit(p_timing_check_limit()));

   if (optional(tCOMMA)) {
      if (peek() == tID)
         vlog_add_param(v, p_notifier());
   }

   consume(tRPAREN);
   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_skipped_timing_check(void)
{
   // $timeskew_timing_check | $fullskew_timing_check
   //   | $nochange_timing_check

   EXTEND("timing check");

   ident_t id = peek_ident(1);
   consume(tSYSTASK);

   warn_at(&state.last_loc, "timing check %pQ is not supported and will be "
           "ignored", id);

   if (peek() == tLPAREN) {
      int depth = 0;
      do {
         const token_t tok = peek();
         if (tok == tEOF || tok == tSEMI || tok == tENDSPECIFY)
            break;

         skip_token();
         depth += (tok == tLPAREN) - (tok == tRPAREN);
      } while (depth > 0);
   }

   consume(tSEMI);
   return NULL;
}

static bool is_other_timing_check(ident_t id)
{
   return id == ident_new("$timeskew") || id == ident_new("$fullskew")
      || id == ident_new("$nochange");
}

static vlog_node_t p_system_timing_check(vlog_node_t parent)
{
   // $setup_timing_check | $hold_timing_check | $setuphold_timing_check
   //   | $recovery_timing_check | $removal_timing_check | $recrem_timing_check
   //   | $skew_timing_check | $timeskew_timing_check | $fullskew_timing_check
   //   | $period_timing_check | $width_timing_check | $nochange_timing_check

   BEGIN("system timing check");

   switch (peek()) {
   case tDLRSETUP:
   case tDLRHOLD:
      return p_setup_or_hold_timing_check();
   case tDLRRECOVERY:
   case tDLRREMOVAL:
      return p_recovery_or_removal_timing_check();
   case tDLRWIDTH:
      return p_width_timing_check();
   case tDLRPERIOD:
      return p_period_timing_check();
   case tDLRSETUPHOLD:
   case tDLRRECREM:
      return p_setuphold_or_recrem_timing_check(parent);
   case tSYSTASK:
      if (peek_ident(1) == ident_new("$skew"))
         return p_skew_timing_check();
      else if (is_other_timing_check(peek_ident(1)))
         return p_skipped_timing_check();
      else {
         consume(tSYSTASK);
         parse_error(&state.last_loc, "%pQ is not a timing check",
                     state.last_lval.ident);
         drop_tokens_until(&state, tSEMI);
         return NULL;
      }
   default:
      should_not_reach_here();
   }
}

static vlog_node_t p_pulse_control_specparam(void)
{
   // PATHPULSE$ = (reject_limit_value [, error_limit_value])
   //   | PATHPULSE$specify_input_terminal_descriptor
   //       $specify_output_terminal_descriptor =
   //       (reject_limit_value [, error_limit_value])

   BEGIN("pulse control specparam");

   vlog_node_t v = vlog_new(V_SPECPARAM);
   vlog_set_ident(v, ident_new("PATHPULSE$"));

   consume(tID);
   consume(tEQ);

   if (optional(tLPAREN)) {
      vlog_set_value(v, p_constant_mintypmax_expression());

      if (optional(tCOMMA))
         (void)p_constant_mintypmax_expression();

      consume(tRPAREN);
   }
   else {
      // Accepted by other simulators and present in Xilinx models
      vlog_set_value(v, p_constant_mintypmax_expression());
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_specparam_assignment(vlog_node_t type)
{
   // specparam_identifier = constant_mintypmax_expression
   //   | pulse_control_specparam

   BEGIN("specparam assignment");

   if (peek() == tID
       && ident_starts_with(peek_ident(1), ident_new("PATHPULSE$")))
      return p_pulse_control_specparam();
   else {
      vlog_node_t v = vlog_new(V_SPECPARAM);
      vlog_set_ident(v, p_identifier());

      consume(tEQ);

      vlog_node_t value = p_constant_mintypmax_expression();
      if (type != NULL) {
         // The value has the range of the declaration, see 1800-2023
         // section 6.20.5
         vlog_node_t cast = vlog_new(V_CAST);
         vlog_set_subkind(cast, V_CAST_TYPE);
         vlog_set_type(cast, type);
         vlog_set_value(cast, value);
         vlog_set_loc(cast, vlog_loc(value));
         value = cast;
      }

      vlog_set_value(v, value);

      vlog_set_loc(v, CURRENT_LOC);
      vlog_symtab_put_specparam(symtab, v);
      return v;
   }
}

static void p_list_of_specparam_assignments(vlog_node_t parent,
                                            vlog_node_t type)
{
   // specparam_assignment { , specparam_assignment }

   BEGIN("list of specparam assignments");

   do {
      vlog_add_decl(parent, p_specparam_assignment(type));
   } while (optional(tCOMMA));
}

static void p_specparam_declaration(vlog_node_t parent)
{
   // specparam [ packed_dimension ] list_of_specparam_assignments ;

   BEGIN("specparam declaration");

   consume(tSPECPARAM);

   vlog_node_t type = NULL;
   if (peek() == tLSQUARE) {
      type = logic_type();
      vlog_add_range(type, p_packed_dimension());
      vlog_set_loc(type, CURRENT_LOC);
   }

   p_list_of_specparam_assignments(parent, type);

   consume(tSEMI);
}

static bool scan_pulse_declaration(void)
{
   if (peek() != tID)
      return false;

   ident_t id = peek_ident(1);
   return icmp(id, "pulsestyle_onevent") || icmp(id, "pulsestyle_ondetect")
      || icmp(id, "showcancelled") || icmp(id, "noshowcancelled");
}

static void p_pulse_declaration(void)
{
   // pulsestyle_onevent list_of_path_outputs ;
   //   | pulsestyle_ondetect list_of_path_outputs ;
   //   | showcancelled list_of_path_outputs ;
   //   | noshowcancelled list_of_path_outputs ;

   BEGIN("pulse style declaration");

   ident_t id = p_identifier();

   do {
      (void)p_select(p_identifier());
   } while (optional(tCOMMA));

   consume(tSEMI);

   warn_at(CURRENT_LOC, "sorry, %s has no effect", istr(id));
}

static void p_specify_item(vlog_node_t parent)
{
   // specparam_declaration | pulsestyle_declaration | showcancelled_declaration
   //   | path_declaration | system_timing_check

   BEGIN("specify item");

   if (scan_pulse_declaration()) {
      p_pulse_declaration();
      return;
   }

   switch (peek()) {
   case tSPECPARAM:
      p_specparam_declaration(parent);
      break;
   case tLPAREN:
   case tIF:
   case tIFNONE:
      {
         vlog_node_t path = p_path_declaration();
         if (path != NULL)
            vlog_add_stmt(parent, path);
      }
      break;
   case tDLRSETUP:
   case tDLRHOLD:
   case tDLRRECOVERY:
   case tDLRREMOVAL:
   case tDLRSETUPHOLD:
   case tDLRRECREM:
   case tDLRWIDTH:
   case tDLRPERIOD:
   case tSYSTASK:
      {
         vlog_node_t tcheck = p_system_timing_check(parent);
         // TODO: Remove once all timing checks are supported.
         if (tcheck != NULL)
            vlog_add_stmt(parent, tcheck);
      }
      break;
   default:
      one_of(tSPECPARAM, tLPAREN, tIF, tIFNONE, tDLRSETUP, tDLRHOLD,
             tDLRRECOVERY, tDLRREMOVAL, tDLRSETUPHOLD, tDLRRECREM,
             tDLRWIDTH, tDLRPERIOD);
   }
}

static vlog_node_t p_specify_block(void)
{
   // specify { specify_item } endspecify

   BEGIN("specify block");

   consume(tSPECIFY);

   vlog_node_t v = vlog_new(V_SPECIFY);
   vlog_set_loc(v, CURRENT_LOC);

   vlog_symtab_push(symtab, v);

   while (not_at_token(tENDSPECIFY))
      p_specify_item(v);

   vlog_symtab_pop(symtab);

   consume(tENDSPECIFY);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_connection_expression(void)
{
   // The type of an assignment pattern is that of the port which is known
   // when the module is elaborated

   if (peek() != tTICK || peek_nth(2) != tLBRACE) {
      // Connected to an interface port
      const bool save_plain = plain_instance;
      plain_instance = true;
      vlog_node_t v = p_expression();
      plain_instance = save_plain;
      return v;
   }

   untyped_pattern = true;
   vlog_node_t v = p_assignment_pattern_expression(NULL);
   untyped_pattern = false;
   return v;
}

static vlog_node_t p_ordered_port_connection(void)
{
   // { attribute_instance } [ expression ]

   BEGIN("ordered port connection");

   optional_attributes();

   vlog_node_t v = vlog_new(V_PORT_CONN);

   if (not_at_token(tCOMMA, tRPAREN))
      vlog_set_value(v, p_connection_expression());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void import_unit_scope(void)
{
   // The objects in the compilation unit scope can be connected by .* but
   // this is only expanded when the ports are known

   vlog_node_t scope = vlog_symtab_static_scope(symtab);
   if (scope == NULL)
      return;

   for (int i = 0; i < namespaces.count; i++) {
      vlog_node_t unit = namespaces.items[i];

      bool found = false;
      const int nunit = vlog_decls(unit);
      for (int j = 0; j < nunit && !found; j++) {
         const vlog_kind_t kind = vlog_kind(vlog_decl(unit, j));
         found = kind == V_VAR_DECL || kind == V_NET_DECL;
      }

      const int ndecls = vlog_decls(scope);
      for (int j = 0; j < ndecls && found; j++) {
         vlog_node_t d = vlog_decl(scope, j);
         if (vlog_kind(d) == V_IMPORT_DECL && vlog_has_ref(d)
             && vlog_ref(d) == unit)
            found = false;   // Already there
      }

      if (found) {
         vlog_node_t d = vlog_new(V_IMPORT_DECL);
         vlog_set_loc(d, CURRENT_LOC);
         vlog_set_ref(d, unit);

         vlog_add_decl(scope, d);
      }
   }
}

static vlog_node_t p_named_port_connection(void)
{
   // { attribute_instance } . port_identifier [ ( [ expression ] ) ]
   //    | { attribute_instance } .*

   BEGIN("named port connection");

   optional_attributes();

   vlog_node_t v = vlog_new(V_PORT_CONN);

   if (optional(tDOTSTAR)) {
      // Expanded during elaboration when the ports are known
      vlog_set_ident(v, ident_new("*"));
      vlog_set_loc(v, CURRENT_LOC);
      import_unit_scope();
      return v;
   }

   consume(tDOT);

   vlog_set_ident(v, p_identifier());

   if (optional(tLPAREN)) {

      if (peek() != tRPAREN)
         vlog_set_value(v, p_connection_expression());

      consume(tRPAREN);
   }
   else {
      // Same as .name(name) but does not create an implicit net, see
      // 1800-2023 section 23.3.2.3
      const bool is_iface =
         is_instance(vlog_symtab_query(symtab, vlog_ident(v)));

      vlog_node_t ref = vlog_new(is_iface ? V_MOD_REF : V_REF);
      vlog_set_ident(ref, vlog_ident(v));
      vlog_set_loc(ref, CURRENT_LOC);

      vlog_symtab_set_implicit(symtab, V_NET_NONE);
      vlog_symtab_lookup(symtab, ref);
      vlog_symtab_set_implicit(symtab, implicit_kind);

      vlog_set_value(v, ref);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_list_of_port_connections(vlog_node_t inst)
{
   // ordered_port_connection { , ordered_port_connection }
   //   | named_port_connection { , named_port_connection }

   BEGIN("list of port connections");

   vlog_symtab_set_implicit(symtab, implicit_kind);

   bool ordered = false, named = false, mixed = false, star = false;
   do {
      skip_over_attributes();

      if (scan(tDOT, tDOTSTAR)) {
         if (peek() == tDOTSTAR) {
            if (star)
               parse_error(&state.last_loc, "the .* port connection can only "
                           "appear once");
            star = true;
         }

         vlog_add_param(inst, p_named_port_connection());
         named = true;

         // The ports are still connected as written
         if (ordered && !mixed) {
            rule_at(CURRENT_LOC, "named and ordered port connections should "
                    "not be mixed");
            mixed = true;
         }
      }
      else {
         vlog_add_param(inst, p_ordered_port_connection());
         ordered = true;

         if (named && !mixed) {
            parse_error(CURRENT_LOC, "an ordered port connection cannot "
                        "follow a named one");
            mixed = true;
         }
      }
   } while (optional(tCOMMA));

   vlog_symtab_set_implicit(symtab, V_NET_NONE);
}

static void p_name_of_instance(vlog_node_t inst)
{
   // instance_identifier { unpacked_dimension }

   BEGIN("name of instance");

   vlog_set_ident(inst, p_identifier());

   while (peek() == tLSQUARE) {
      vlog_node_t dim = p_unpacked_dimension();
      if (vlog_ranges(inst) == 0)
         vlog_add_range(inst, dim);
      else
         parse_error(vlog_loc(dim), "sorry, instance arrays with more than "
                     "one dimension are not supported");
   }
}

static void put_instance(vlog_node_t inst, ident_t module)
{
   if (instances == NULL)
      instances = hash_new(16);

   hash_put(instances, inst, module);
}

static void free_instances(void)
{
   if (instances != NULL) {
      hash_free(instances);
      instances = NULL;
   }
}

static vlog_node_t p_hierarchical_instance(void)
{
   // name_of_instance ( [ list_of_port_connections ] )

   BEGIN("hierarchical instance");

   vlog_node_t v = vlog_new(V_MOD_INST);
   p_name_of_instance(v);

   consume(tLPAREN);

   if (peek() != tRPAREN)
      p_list_of_port_connections(v);

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   vlog_symtab_put(symtab, v);
   return v;
}

static vlog_node_t p_udp_instance(void)
{
   // [ name_of_instance ] ( output_terminal , input_terminal
   //   { , input_terminal } )

   BEGIN("udp instance");

   vlog_node_t v = vlog_new(V_MOD_INST);
   if (peek() == tID)
      p_name_of_instance(v);
   else
      vlog_set_ident(v, ident_uniq("$unnamed"));

   consume(tLPAREN);

   p_list_of_port_connections(v);

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_param_expression(void)
{
   // mintypmax_expression | data_type | $

   BEGIN("param expression");

   if (scan_type_argument())
      return p_data_type();
   else if (peek() == tTICK) {
      // The type is known when the module is elaborated
      untyped_pattern = true;
      vlog_node_t v = p_assignment_pattern_expression(NULL);
      untyped_pattern = false;
      return v;
   }
   else
      return p_mintypmax_expression(NULL);
}

static vlog_node_t p_named_parameter_assignment(void)
{
   // . parameter_identifier ( [ param_expression ] )

   BEGIN("named parameter assignment");

   consume(tDOT);

   vlog_node_t v = vlog_new(V_PARAM_ASSIGN);
   vlog_set_ident(v, p_identifier());

   consume(tLPAREN);

   if (peek() != tRPAREN)
      vlog_set_value(v, p_param_expression());

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_ordered_parameter_assignment(void)
{
   // param_expression

   BEGIN("ordered parameter assignment");

   vlog_node_t v = vlog_new(V_PARAM_ASSIGN);
   vlog_set_value(v, p_param_expression());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_list_of_parameter_assignments(vlog_node_t inst)
{
   // ordered_parameter_assignment { , ordered_parameter_assignment }
   //   | named_parameter_assignment { , named_parameter_assignment }

   BEGIN("list of parameter assignments");

   do {
      if (peek() == tDOT)
         vlog_add_param(inst, p_named_parameter_assignment());
      else
         vlog_add_param(inst, p_ordered_parameter_assignment());
   } while (optional(tCOMMA));
}

static void p_parameter_value_assignment(vlog_node_t inst)
{
   // # ( [ list_of_parameter_assignments ] )

   BEGIN("parameter value assignment");

   consume(tHASH);

   if (peek() == tLPAREN) {
      consume(tLPAREN);

      if (peek() != tRPAREN)
         p_list_of_parameter_assignments(inst);

      consume(tRPAREN);
   }
   else {
      // A single delay for a primitive, also accepted by other simulators
      // as the value of the first parameter of a module
      vlog_node_t value;
      if (peek() == tID) {
         value = vlog_new(V_REF);
         vlog_set_ident(value, p_identifier());
         vlog_set_loc(value, &state.last_loc);
         vlog_symtab_lookup(symtab, value);
      }
      else if (scan(tUNSNUM, tREAL, tTIMELIT))
         value = p_primary();
      else {
         one_of(tLPAREN, tID, tUNSNUM, tREAL, tTIMELIT);
         return;
      }

      vlog_node_t v = vlog_new(V_PARAM_ASSIGN);
      vlog_set_value(v, value);
      vlog_set_loc(v, CURRENT_LOC);

      vlog_add_param(inst, v);
   }

   if (time_scale > 1) {
      // The values are delays if this is an instance of a primitive: save
      // the time unit and the precision, see elab_primitive_list
      vlog_node_t unit = vlog_new(V_NUMBER);
      vlog_set_number(unit, number_from_int(time_scale));

      vlog_node_t prec = vlog_new(V_NUMBER);
      vlog_set_number(prec, number_from_int(get_time_precision()));

      vlog_node_t scale = vlog_new(V_DELAY_CONTROL);
      vlog_set_value(scale, unit);
      vlog_add_param(scale, prec);
      vlog_set_loc(scale, CURRENT_LOC);

      vlog_set_delay(inst, scale);
   }
}

static void p_module_or_udp_instantiation(vlog_node_t mod)
{
   // module_identifier [ parameter_value_assignment ] hierarchical_instance
   //   { , hierarchical_instance } ;
   //
   // udp_identifier [ drive_strength ] [ delay2 ] udp_instance
   //   { , udp_instance } ;

   BEGIN("module instantiation");

   vlog_node_t v = vlog_new(V_INST_LIST);
   vlog_set_ident(v, p_identifier());

   if (module_names != NULL)
      hset_insert(module_names, vlog_ident(v));

   if (peek() == tHASH)
      p_parameter_value_assignment(v);

   do {
      if (peek() == tLPAREN)
         vlog_add_stmt(v, p_udp_instance());
      else {
         vlog_node_t inst = p_hierarchical_instance();
         vlog_add_stmt(v, inst);

         put_instance(inst, vlog_ident(v));
      }
   } while (optional(tCOMMA));

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);

   vlog_add_stmt(mod, v);
}

static vlog_node_t p_defparam_assignment(void)
{
   // hierarchical_parameter_identifier = constant_mintypmax_expression

   BEGIN("defparam assignment");

   vlog_node_t v = vlog_new(V_DEFPARAM);

   vlog_node_t scope = vlog_symtab_static_scope(symtab);
   if (peek_nth(2) == tEQ && vlog_kind(scope) == V_MODULE) {
      // Parameter of the module which contains the statement
      vlog_node_t mr = vlog_new(V_MOD_REF);
      vlog_set_ident(mr, vlog_ident2(scope));

      vlog_node_t target = vlog_new(V_HIER_REF);
      vlog_set_ident(target, p_identifier());
      vlog_set_value(target, mr);
      vlog_set_loc(target, &state.last_loc);
      vlog_set_loc(mr, &state.last_loc);

      vlog_set_target(v, target);
   }
   else
      vlog_set_target(v, p_hierarchical_identifier(NULL));

   consume(tEQ);

   vlog_set_value(v, p_constant_mintypmax_expression());

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_list_of_defparam_assignments(vlog_node_t parent)
{
   // defparam_assignment { , defparam_assignment }

   BEGIN("list of defparam assignments");

   do {
      vlog_add_stmt(parent, p_defparam_assignment());
   } while (optional(tCOMMA));
}

static void p_parameter_override(vlog_node_t parent)
{
   // defparam list_of_defparam_assignments ;

   BEGIN("parameter override");

   consume(tDEFPARAM);

   p_list_of_defparam_assignments(parent);

   consume(tSEMI);
}

static ident_t bind_unit_name(void)
{
   // The library unit for a group of bind directives in this file

   char hash[SHA_HEX_LEN];
   get_hex_hash(loc_file_str(&file_loc) ?: "", hash);

   ident_t name = ident_sprintf("%s$BIND$%d", hash, next_bind);
   return ident_prefix(lib_name(lib_work()), name, '.');
}

static vlog_node_t p_bind_target_instance(void)
{
   // hierarchical_identifier constant_bit_select

   BEGIN("bind target instance");

   LOCAL_TEXT_BUF tb = tb_new();

   do {
      if (tb_len(tb) > 0)
         tb_append(tb, '.');

      if (tb_len(tb) == 0 && peek() == tSYSTASK) {
         consume(tSYSTASK);
         if (!icmp(state.last_lval.ident, "$root"))
            parse_error(&state.last_loc, "%pQ is not a scope",
                        state.last_lval.ident);
      }
      else
         tb_istr(tb, p_identifier());

      if (optional(tLSQUARE)) {
         // Name of a loop generate block or an instance in an array
         const bool negate = optional(tMINUS);
         tb_printf(tb, "[%s%"PRIu64"]", negate ? "-" : "",
                   (uint64_t)p_unsigned_integer());
         consume(tRSQUARE);
      }
   } while (optional(tDOT));

   vlog_node_t v = vlog_new(V_MOD_REF);
   vlog_set_ident(v, ident_new(tb_get(tb)));
   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_bind_target(vlog_node_t v)
{
   // bind_target_scope [ : bind_target_instance_list ] | bind_target_instance

   BEGIN("bind target");

   vlog_set_value(v, p_bind_target_instance());

   if (optional(tCOLON)) {
      do {
         vlog_add_param(v, p_bind_target_instance());
      } while (optional(tCOMMA));
   }
}

static vlog_node_t p_bind_directive(void)
{
   // bind bind_target_scope [ : bind_target_instance_list ]
   //      bind_instantiation ;
   //   | bind bind_target_instance bind_instantiation ;

   BEGIN("bind directive");

   consume(tBIND);

   vlog_node_t v = vlog_new(V_BIND);
   vlog_set_loc(v, &state.last_loc);
   vlog_set_subkind(v, implicit_kind);

   // The names in the instantiation belong to the scope of the target which
   // is only known during elaboration, see 1800-2023 section 23.11.  Keep
   // the text and analyse it when this is done, see vlog_apply_bind.
   assert(state.tokenq_head == state.tokenq_tail);

   LOCAL_TEXT_BUF tb = tb_new();
   record_input(tb);

   p_bind_target(v);

   vlog_set_ident2(v, p_identifier());

   const bool end = peek() == tSEMI;

   if (!scan(tHASH, tID))
      expect(tHASH, tID);

   if (!end)
      drop_tokens_until(&state, tSEMI);

   record_input(NULL);

   const size_t len = tb_len(tb);
   if (len == 0 || tb_get(tb)[len - 1] != ';')
      parse_error(vlog_loc(v), "missing semicolon after bind directive");
   else if (len >= UINT16_MAX) {
      parse_error(vlog_loc(v), "sorry, this bind directive is too long");
      tb_rewind(tb);
   }

   tb_append(tb, ' ');   // Cannot be empty

   vlog_set_ident(v, ident_new_n(tb_get(tb), tb_len(tb)));

   for (int i = 0; i < namespaces.count; i++) {
      vlog_node_t d = vlog_new(V_IMPORT_DECL);
      vlog_set_loc(d, vlog_loc(v));
      vlog_set_ref(d, namespaces.items[i]);

      vlog_add_decl(v, d);
   }

   return v;
}

void vlog_apply_bind(vlog_node_t mod, vlog_node_t bind)
{
   // Add the instances from a bind directive to a copy of the target module

   const loc_t *loc = vlog_loc(bind);

   LOCAL_TEXT_BUF tb = tb_new();
   tb_istr(tb, vlog_ident(bind));

   unit_open = false;

   input_from_buffer(tb_get(tb), tb_len(tb), loc->file_ref, SOURCE_VERILOG);
   input_position(loc->first_line, loc->first_column + loc->column_delta + 1);
   push_keywords(VLOG_1800_2023);
   scan_as_verilog();

   for (int i = 0; i < ARRAY_LEN(atom_types); i++)
      atom_types[i] = NULL;

   symtab = vlog_symtab_new();
   vlog_symtab_push(symtab, NULL);
   vlog_symtab_poison(symtab, error_marker());

   const int nspaces = vlog_decls(bind);
   for (int i = 0; i < nspaces; i++)
      vlog_symtab_open(symtab, vlog_ref(vlog_decl(bind, i)));

   vlog_symtab_push(symtab, mod);
   vlog_symtab_open(symtab, mod);

   const int nstmts = vlog_stmts(mod), ndecls = vlog_decls(mod);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(mod, i);
      if (vlog_kind(s) != V_INST_LIST)
         continue;

      const int ninsts = vlog_stmts(s);
      for (int j = 0; j < ninsts; j++) {
         vlog_node_t inst = vlog_stmt(s, j);
         vlog_symtab_put(symtab, inst);
         put_instance(inst, vlog_ident(s));
      }
   }

   implicit_kind = vlog_subkind(bind);

   vlog_node_t target = vlog_new(V_BIND);
   p_bind_target(target);
   p_module_or_udp_instantiation(mod);

   vlog_symtab_pop(symtab);
   vlog_symtab_pop(symtab);
   vlog_symtab_free(symtab);
   symtab = NULL;

   free_instances();
   pop_keywords();

   for (int i = 0; i < ARRAY_LEN(atom_types); i++)
      atom_types[i] = NULL;

   const int new_ndecls = vlog_decls(mod);
   for (int i = ndecls; i < new_ndecls; i++) {
      // Most likely an error in the name
      vlog_node_t d = vlog_decl(mod, i);
      diag_t *w = diag_new(DIAG_WARN, vlog_loc(d));
      diag_printf(w, "%pQ is not declared in module %pQ and creates an "
                  "implicit net", vlog_ident(d), vlog_ident2(mod));
      diag_hint(w, vlog_loc(d), "used here");
      diag_hint(w, vlog_loc(mod), "%pQ declared here", vlog_ident2(mod));
      diag_emit(w);
   }
}

static bool scan_named_instance(void)
{
   // True if there are port connections after the name of the object that
   // is declared as in "t #(...) u (...)"

   int n = 2;
   if (peek_nth(n) == tHASH && peek_nth(++n) == tLPAREN) {
      for (int depth = 0; n < TOKENQ_SIZE - 2; ) {
         const token_t tok = peek_nth(n++);
         if (tok == tLPAREN)
            depth++;
         else if (tok == tRPAREN && --depth == 0)
            break;
      }
   }
   else if (n > 2)
      n++;

   if (peek_nth(n) != tID)
      return false;

   for (n++; n < TOKENQ_SIZE - 2; n++) {
      switch (peek_nth(n)) {
      case tLPAREN:
         return true;
      case tLSQUARE:
         while (n < TOKENQ_SIZE - 2 && peek_nth(n) != tRSQUARE)
            n++;
         break;
      default:
         return false;
      }
   }

   return false;
}

static bool scan_instantiation(void)
{
   // True if the tokens after an identifier can only belong to the
   // instantiation of a module or primitive with this name

   switch (peek_nth(2)) {
   case tHASH:
   case tLPAREN:
      return true;
   case tID:
      return peek_nth(3) == tLPAREN || peek_nth(3) == tLSQUARE;
   default:
      return false;
   }
}

static bool p_unsupported_item(void)
{
   // Reserved words of constructs which are not implemented and would
   // otherwise be taken for the name of a module

   ident_t name = peek_ident(1);

   if (icmp(name, "extern")) {
      switch (peek_nth(2)) {
      case tFUNCTION:
      case tTASK:
      case tMODULE:
      case tINTERFACE:
      case tPROGRAM:
      case tPRIMITIVE:
      case tID:
         p_identifier();
         parse_error(CURRENT_LOC, "sorry, extern declarations are not "
                     "supported");
         drop_tokens_until(&state, tSEMI);
         return true;
      default:
         return false;
      }
   }
   else if (scan_let_declaration()) {
      p_let_declaration(NULL);
      return true;
   }
   else if (scan_clocking_declaration()) {
      p_clocking_declaration();
      return true;
   }
   else if (icmp(name, "checker") && peek_nth(2) == tID
            && (module_depth == 0 || peek_nth(3) == tSEMI)) {
      // In a module this could also be an instance
      p_identifier();
      parse_error(CURRENT_LOC, "sorry, checkers are not supported");

      static const char *const words[] = { "endchecker", NULL };
      while (not_at_token(tEOF) && !scan_word(1, words))
         skip_token();

      optional(tID);

      if (optional(tCOLON))
         p_identifier();

      return true;
   }

   return false;
}

static bool p_mos_switch_instantiation(vlog_node_t mod)
{
   // mos_switchtype [ delay3 ] mos_switch_instance
   //     { , mos_switch_instance } ;
   //  | cmos_switchtype [ delay3 ] cmos_switch_instance
   //     { , cmos_switch_instance } ;

   static const struct {
      const char      *name;
      vlog_gate_kind_t kinds[2];
      int              count;
   } switches[] = {
      { "nmos", { V_GATE_NMOS }, 1 },
      { "pmos", { V_GATE_PMOS }, 1 },
      { "cmos", { V_GATE_NMOS, V_GATE_PMOS }, 2 },
      { "rnmos", { V_GATE_RNMOS }, 1 },
      { "rpmos", { V_GATE_RPMOS }, 1 },
      { "rcmos", { V_GATE_RNMOS, V_GATE_RPMOS }, 2 },
   };

   ident_t name = peek_ident(1);

   int pos = 0;
   for (; pos < ARRAY_LEN(switches); pos++) {
      if (ident_compare(name, ident_new(switches[pos].name)) == 0)
         break;
   }

   if (pos == ARRAY_LEN(switches))
      return false;

   BEGIN("gate instantiation");

   p_identifier();

   vlog_node_t st = vlog_new(V_STRENGTH);
   vlog_set_subkind(st, ST_STRONG);

   vlog_node_t delay = NULL;
   if (peek() == tHASH)
      delay = p_delay3();

   do {
      const int count = switches[pos].count;
      vlog_node_t first = p_enable_gate_instance(switches[pos].kinds[0], st);
      if (delay != NULL)
         vlog_set_delay(first, delay);

      if (count == 1) {
         vlog_add_stmt(mod, first);
         continue;
      }

      // A CMOS switch is an NMOS and a PMOS switch in parallel
      const int nparams = vlog_params(first);
      if (nparams != 4) {
         parse_error(CURRENT_LOC, "switch primitive %pQ must have an output, "
                     "a data input and two control inputs", name);
         continue;
      }

      for (int i = 0; i < count; i++) {
         vlog_node_t g = vlog_new(V_GATE_INST);
         vlog_set_subkind(g, switches[pos].kinds[i]);
         vlog_set_ident(g, i == 0 ? vlog_ident(first) :
                        ident_sprintf("%s#p", istr(vlog_ident(first))));
         vlog_set_loc(g, vlog_loc(first));
         vlog_set_target(g, vlog_target(first));
         vlog_add_param(g, st);
         vlog_add_param(g, vlog_param(first, 1));
         vlog_add_param(g, vlog_param(first, 2 + i));

         if (vlog_ranges(first) > 0)
            vlog_add_range(g, vlog_range(first, 0));

         if (delay != NULL)
            vlog_set_delay(g, delay);

         vlog_add_stmt(mod, g);
      }
   } while (optional(tCOMMA));

   consume(tSEMI);
   return true;
}

static void p_module_or_generate_item(vlog_node_t mod)
{
   // { attribute_instance } parameter_override
   //   | { attribute_instance } gate_instantiation
   //   | { attribute_instance } udp_instantiation
   //   | { attribute_instance } module_instantiation
   //   | { attribute_instance } module_common_item

   BEGIN("module or generate item");

   optional_attributes();

   switch (peek()) {
   case tALWAYS:
   case tALWAYSCOMB:
   case tALWAYSFF:
   case tALWAYSLATCH:
   case tWIRE:
   case tUWIRE:
   case tSUPPLY0:
   case tSUPPLY1:
   case tTRI:
   case tTRI0:
   case tTRI1:
   case tTRIAND:
   case tTRIOR:
   case tTRIREG:
   case tWAND:
   case tWOR:
   case tINTERCONNECT:
   case tREG:
   case tSTRUCT:
   case tUNION:
   case tASSIGN:
   case tINITIAL:
   case tTYPEDEF:
   case tENUM:
   case tSVINT:
   case tINTEGER:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tTIME:
   case tTASK:
   case tFUNCTION:
   case tLOCALPARAM:
   case tPARAMETER:
   case tIF:
   case tCASE:
   case tFOR:
   case tEVENT:
   case tGENVAR:
   case tVAR:
   case tCONST:
   case tSTATIC:
   case tAUTOMATIC:
   case tLOGIC:
   case tBIT:
   case tSHORTINT:
   case tLONGINT:
   case tBYTE:
   case tSTRINGK:
   case tCHANDLE:
   case tTYPE:
   case tIMPORT:
   case tEXPORT:
   case tFINAL:
   case tASSERT:
   case tASSUME:
   case tCOVER:
   case tRESTRICT:
   case tPROPERTY:
   case tSEQUENCE:
   case tDEFAULT:
   case tCLOCKING:
   case tSYSTASK:
   case tCLASS:
   case tVIRTUAL:
      p_module_common_item(mod);
      break;
   case tPULLDOWN:
   case tPULLUP:
   case tAND:
   case tNAND:
   case tOR:
   case tNOR:
   case tXOR:
   case tXNOR:
   case tNOT:
   case tBUF:
   case tBUFIF0:
   case tBUFIF1:
   case tNOTIF0:
   case tNOTIF1:
   case tTRAN:
   case tTRANIF0:
   case tTRANIF1:
   case tRTRAN:
   case tRTRANIF0:
   case tRTRANIF1:
      p_gate_instantiation(mod);
      check_program_item("a gate");
      break;
   case tSEMI:
      consume(tSEMI);   // Null item
      break;
   case tDEFPARAM:
      p_parameter_override(mod);
      break;
   case tBIND:
      {
         vlog_node_t v = p_bind_directive();
         if (vlog_kind(mod) == V_MODULE)
            vlog_add_stmt(mod, v);
         else
            parse_error(vlog_loc(v), "sorry, a bind directive in a generate "
                        "block is not supported");
      }
      break;
   case tID:
      if (peek_nth(2) == tCOLON || scan_queue_declaration()
          || scan_let_declaration()) {
         p_module_common_item(mod);
         break;
      }
      else if (peek_reference() == NULL && p_mos_switch_instantiation(mod))
         break;
      else if (peek_reference() == NULL && p_unsupported_item())
         break;
      else {
         vlog_node_t ref = peek_reference();
         if (ref == NULL && !peek_scope()) {
            p_module_or_udp_instantiation(mod);
            check_program_item("an instance");
            break;
         }
         else if (!peek_scope() && scan_instantiation()
                  && (!is_data_type(ref) || scan_named_instance())) {
            // Modules have a separate name space, see 1800-2023 section 3.13
            p_module_or_udp_instantiation(mod);
            check_program_item("an instance");
            break;
         }
         else if (peek_scope() || is_data_type(ref) || peek_nth(2) == tID) {
            p_module_common_item(mod);
            break;
         }
      }
      // Fall-through
   default:
      expect(tALWAYS, tALWAYSCOMB, tALWAYSFF, tALWAYSLATCH, tWIRE, tUWIRE,
             tSUPPLY0, tSUPPLY1, tTRI,  tTRI0, tTRI1, tTRIAND, tTRIOR, tTRIREG,
             tWAND, tWOR, tINTERCONNECT, tREG, tSTRUCT, tUNION, tASSIGN,
             tINITIAL, tTYPEDEF, tENUM, tSVINT, tINTEGER, tSVREAL, tSHORTREAL,
             tREALTIME, tTIME, tTASK, tFUNCTION, tLOCALPARAM, tPARAMETER, tIF,
             tCASE, tFOR, tEVENT, tGENVAR, tVAR, tLOGIC, tBIT, tSHORTINT,
             tLONGINT, tBYTE, tSTRINGK, tIMPORT, tFINAL, tASSERT, tASSUME,
             tCOVER, tRESTRICT, tPROPERTY, tSEQUENCE, tDEFAULT, tCLOCKING,
             tSYSTASK, tPULLDOWN, tPULLUP, tID, tAND, tNAND, tOR, tNOR,
             tXOR, tXNOR, tNOT, tBUF, tBUFIF0, tBUFIF1, tNOTIF0, tNOTIF1,
             tDEFPARAM, tBIND, tID);
      drop_tokens_until(&state, tSEMI);
   }
}

static void p_generate_region(vlog_node_t mod)
{
   // generate { generate_item } endgenerate

   BEGIN("generate region");

   // Has no real meaning in System Verilog

   // TODO: generate regions do not nest so check mod is V_MODULE

   consume(tGENERATE);

   while (not_at_token(tENDGENERATE))
      p_generate_item(mod);

   consume(tENDGENERATE);
}

static void p_nested_module(vlog_node_t mod)
{
   // module_declaration | program_declaration | interface_declaration

   BEGIN("nested module declaration");

   // The state of the enclosing module is restored at the end
   hash_t *const save_instances = instances;
   const bool save_in_program = in_program;
   const vlog_kind_t save_param_kind = param_kind;
   const vlog_flags_t save_lifetime = lifetime;

   instances = NULL;
   param_kind = V_PARAM_DECL;

   vlog_node_t inner;
   switch (peek()) {
   case tPROGRAM:   inner = p_program_declaration(); break;
   case tINTERFACE: inner = p_interface_declaration(); break;
   default:         inner = p_module_declaration(); break;
   }

   instances = save_instances;
   in_program = save_in_program;
   param_kind = save_param_kind;
   lifetime = save_lifetime;

   ident_t id = vlog_ident2(inner);

   const int nstmts = vlog_stmts(mod);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(mod, i);
      if (vlog_kind(s) == V_NESTED && vlog_ident(s) == id) {
         diag_t *d = diag_new(DIAG_ERROR, vlog_loc(inner));
         diag_printf(d, "duplicate declaration of nested module %pQ", id);
         diag_hint(d, vlog_loc(s), "previous declaration");
         diag_hint(d, vlog_loc(inner), "duplicate declaration");
         diag_emit(d);
         return;
      }
   }

   if (vlog_has_type_params(inner))
      parse_error(vlog_loc(inner), "sorry, a nested module cannot have type "
                  "parameters");

   // The passes over the enclosing module do not visit the reference
   vlog_node_t v = vlog_new(V_NESTED);
   vlog_set_loc(v, vlog_loc(inner));
   vlog_set_ident(v, id);
   vlog_set_ref(v, inner);

   vlog_add_stmt(mod, v);
}

static void add_implicit_instances(vlog_node_t mod)
{
   // A nested module without ports is instantiated once if there is no
   // explicit instance, see 1800-2023 section 23.4

   const int nstmts = vlog_stmts(mod);
   for (int i = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(mod, i);
      if (vlog_kind(s) != V_NESTED || vlog_ports(vlog_ref(s)) > 0
          || hset_contains(module_names, vlog_ident(s)))
         continue;

      vlog_node_t inst = vlog_new(V_MOD_INST);
      vlog_set_loc(inst, vlog_loc(s));
      vlog_set_ident(inst, vlog_ident(s));

      vlog_node_t list = vlog_new(V_INST_LIST);
      vlog_set_loc(list, vlog_loc(s));
      vlog_set_ident(list, vlog_ident(s));
      vlog_add_stmt(list, inst);

      vlog_add_stmt(mod, list);
   }
}

static void p_non_port_module_item(vlog_node_t mod)
{
   // generate_region | module_or_generate_item | specify_block
   //   | { attribute_instance } specparam_declaration | program_declaration
   //   | module_declaration | interface_declaration | timeunits_declaration

   BEGIN("non-port module item");

   if (peek() == tCLASS) {
      p_module_or_generate_item_declaration(mod);
      return;
   }

   switch (peek()) {
   case tALWAYS:
   case tALWAYSCOMB:
   case tALWAYSFF:
   case tALWAYSLATCH:
   case tWIRE:
   case tUWIRE:
   case tSUPPLY0:
   case tSUPPLY1:
   case tTRI:
   case tTRI0:
   case tTRI1:
   case tTRIAND:
   case tTRIOR:
   case tTRIREG:
   case tWAND:
   case tWOR:
   case tINTERCONNECT:
   case tREG:
   case tSTRUCT:
   case tUNION:
   case tASSIGN:
   case tINITIAL:
   case tPULLDOWN:
   case tPULLUP:
   case tID:
   case tATTRBEGIN:
   case tAND:
   case tNAND:
   case tOR:
   case tNOR:
   case tXOR:
   case tXNOR:
   case tNOT:
   case tBUF:
   case tBUFIF0:
   case tBUFIF1:
   case tNOTIF0:
   case tNOTIF1:
   case tTRAN:
   case tTRANIF0:
   case tTRANIF1:
   case tRTRAN:
   case tRTRANIF0:
   case tRTRANIF1:
   case tTYPEDEF:
   case tENUM:
   case tSVINT:
   case tINTEGER:
   case tSVREAL:
   case tSHORTREAL:
   case tREALTIME:
   case tTIME:
   case tTASK:
   case tFUNCTION:
   case tLOCALPARAM:
   case tPARAMETER:
   case tEVENT:
   case tIF:
   case tCASE:
   case tFOR:
   case tGENVAR:
   case tVAR:
   case tCONST:
   case tSTATIC:
   case tAUTOMATIC:
   case tLOGIC:
   case tBIT:
   case tSHORTINT:
   case tLONGINT:
   case tBYTE:
   case tSTRINGK:
   case tCHANDLE:
   case tTYPE:
   case tIMPORT:
   case tEXPORT:
   case tBIND:
   case tDEFPARAM:
   case tFINAL:
   case tASSERT:
   case tASSUME:
   case tCOVER:
   case tRESTRICT:
   case tPROPERTY:
   case tSEQUENCE:
   case tDEFAULT:
   case tCLOCKING:
   case tSYSTASK:
   case tSEMI:
   case tVIRTUAL:
      p_module_or_generate_item(mod);
      break;
   case tSPECIFY:
      vlog_add_stmt(mod, p_specify_block());

      add_delayed_nets(mod);
      break;
   case tSPECPARAM:
      p_specparam_declaration(mod);
      break;
   case tGENERATE:
      p_generate_region(mod);
      break;
   case tTIMEUNIT:
   case tTIMEPREC:
      p_timeunits_declaration(mod);
      break;
   case tMODULE:
   case tPROGRAM:
   case tINTERFACE:
      check_program_item("another module, interface or program");
      p_nested_module(mod);
      break;
   default:
      one_of(tALWAYS, tALWAYSCOMB, tALWAYSFF, tALWAYSLATCH, tWIRE, tUWIRE,
             tSUPPLY0, tSUPPLY1, tTRI, tTRI0, tTRI1, tTRIAND, tTRIOR, tTRIREG,
             tWAND, tWOR, tINTERCONNECT, tREG, tSTRUCT, tUNION, tASSIGN,
             tPULLDOWN, tPULLUP, tID, tATTRBEGIN, tAND, tNAND, tOR, tNOR, tXOR,
             tXNOR, tNOT, tBUF, tBUFIF0, tBUFIF1, tNOTIF0, tNOTIF1, tTYPEDEF,
             tENUM, tSVINT, tINTEGER, tSVREAL, tSHORTREAL, tREALTIME, tTIME,
             tTASK, tFUNCTION, tLOCALPARAM, tPARAMETER, tEVENT, tIF, tCASE,
             tFOR, tGENVAR, tVAR, tLOGIC, tBIT, tSHORTINT, tLONGINT, tBYTE,
             tSTRINGK, tIMPORT, tDEFPARAM, tBIND, tFINAL, tASSERT, tASSUME, tCOVER,
             tRESTRICT, tPROPERTY, tSEQUENCE, tDEFAULT, tCLOCKING,
             tSYSTASK, tSPECIFY, tSPECPARAM, tGENERATE, tMODULE, tPROGRAM, tINTERFACE);
      drop_tokens_until(&state, tSEMI);
   }
}

static bool scan_nonansi_interface_port(vlog_node_t mod)
{
   // The name in a declaration like "bus_if b;" or "bus_if.master b;" must
   // be in the list of ports

   if (peek() == tINTERFACE) {
      // Declares a nested interface if there is no port with this name
      const int nports = vlog_ports(mod);
      for (int i = 0; i < nports; i++) {
         if (peek_nth(2) == tID && vlog_ident(vlog_port(mod, i)) == peek_ident(2))
            return true;
      }

      return peek_nth(2) != tID || peek_nth(3) == tCOMMA;
   }
   else if (peek() != tID)
      return false;

   int n = 2;
   if (peek_nth(2) == tDOT && peek_nth(3) == tID)
      n = 4;

   if (peek_nth(n) != tID)
      return false;

   switch (peek_nth(n + 1)) {
   case tSEMI:
   case tCOMMA:
   case tLSQUARE:
      break;
   default:
      return false;
   }

   vlog_node_t d = vlog_symtab_query(symtab, peek_ident(1));
   if (d != NULL && is_data_type(d))
      return false;

   ident_t id = peek_ident(n);
   const int nports = vlog_ports(mod);
   for (int i = 0; i < nports; i++) {
      vlog_node_t ref = vlog_port(mod, i);
      if (vlog_ident(ref) == id)
         return !vlog_has_ref(ref);
   }

   return n == 4;
}

static void p_interface_port_declaration(vlog_node_t mod);

static void p_module_item(vlog_node_t mod)
{
   // port_declaration ; | non_port_module_item

   BEGIN("module item");

   skip_over_attributes();

   if (scan(tINOUT, tINPUT, tOUTPUT)) {
      p_port_declaration(mod);
      consume(tSEMI);
   }
   else if (scan_nonansi_interface_port(mod)) {
      p_interface_port_declaration(mod);
      consume(tSEMI);
   }
   else
      p_non_port_module_item(mod);
}

static bool scan_interface_port(void)
{
   // True if the next tokens are an interface port header followed by the
   // name of a port.  The interface may not have been analysed yet.

   if (peek() == tINTERFACE)
      return true;
   else if (peek() != tID)
      return false;

   vlog_node_t d = vlog_symtab_query(symtab, peek_ident(1));
   if (d != NULL && is_data_type(d))
      return false;

   return peek_nth(2) == tID
      || (peek_nth(2) == tDOT && peek_nth(3) == tID && peek_nth(4) == tID);
}

static vlog_node_t p_interface_port_header(void)
{
   // interface_identifier [ . modport_identifier ]
   //   | interface [ . modport_identifier ]

   BEGIN("interface port header");

   vlog_node_t v = vlog_new(V_INTERFACE_PORT);

   if (!optional(tINTERFACE))
      vlog_set_ident2(v, p_identifier());

   if (optional(tDOT)) {
      vlog_node_t mr = vlog_new(V_MOD_REF);
      vlog_set_ident(mr, p_identifier());
      vlog_set_loc(mr, &state.last_loc);

      vlog_set_value(v, mr);
   }

   return v;
}

static vlog_node_t p_interface_port_identifier(vlog_node_t mod,
                                               vlog_node_t header)
{
   // interface_identifier { unpacked_dimension }

   BEGIN("interface identifier");

   vlog_node_t v = vlog_new(V_INTERFACE_PORT);
   vlog_set_ident(v, p_identifier());
   vlog_set_loc(v, &state.last_loc);

   if (vlog_has_ident2(header))
      vlog_set_ident2(v, vlog_ident2(header));

   if (vlog_has_value(header))
      vlog_set_value(v, vlog_value(header));

   while (peek() == tLSQUARE) {
      vlog_node_t dim = p_unpacked_dimension();
      if (vlog_ranges(v) == 0)
         vlog_add_range(v, dim);
      else
         parse_error(vlog_loc(dim), "sorry, interface ports with more than "
                     "one dimension are not supported");
   }

   vlog_add_decl(mod, v);
   vlog_symtab_put(symtab, v);
   return v;
}

static void p_interface_port_declaration(vlog_node_t mod)
{
   // interface_identifier list_of_interface_identifiers
   //   | interface_identifier . modport_identifier
   //        list_of_interface_identifiers

   BEGIN("interface port declaration");

   vlog_node_t header = p_interface_port_header();
   if (!vlog_has_ident2(header))
      parse_error(&state.last_loc, "a generic interface port can only be "
                  "declared in the list of ports");

   do {
      declare_port(mod, p_interface_port_identifier(mod, header));
   } while (optional(tCOMMA));
}

static void p_ansi_port_declaration(vlog_node_t mod, v_port_kind_t *kind,
                                    vlog_net_kind_t *net, bool *is_net,
                                    bool *is_var, vlog_node_t *dt,
                                    vlog_node_t *iface)
{
   // [ net_port_header | interface_port_header ] port_identifier
   //     { unpacked_dimension } [ = constant_expression ]
   // | [ variable_port_header ] port_identifier { variable_dimension }
   //     [ = constant_expression ]
   // | [ port_direction ] . port_identifier ( [ expression ] )

   BEGIN("ANSI port declaration");

   if (scan_interface_port())
      *iface = p_interface_port_header();
   else if (*iface != NULL && (peek() != tID || scan_type_identifier()))
      *iface = NULL;

   if (*iface != NULL) {
      vlog_node_t v = p_interface_port_identifier(mod, *iface);

      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_loc(ref, vlog_loc(v));
      vlog_set_ident(ref, vlog_ident(v));
      vlog_set_ref(ref, v);

      vlog_add_port(mod, ref);
      return;
   }

   if (peek() != tID || scan_type_identifier())
      p_net_port_header(kind, net, is_net, is_var, dt);
   else if (*dt == NULL)
      *dt = implicit_type();

   ident_t id, ext;
   p_external_identifier(&id, &ext);

   if (*kind != V_PORT_REF)
      ;
   else if (*is_net || is_implicit_data_type(*dt)) {
      *kind = V_PORT_INOUT;   // See 1800-2023 section 23.2.2.3
      if (vlog_kind(mod) == V_MODULE)
         vlog_set_flags(mod, VLOG_F_NO_DIR);
   }
   else {
      // The same rule applies here but this is more often a mistake
      rule_at(&state.last_loc, "port %pQ without a direction is treated as "
              "an input port", id);
      *kind = V_PORT_INPUT;
   }

   vlog_node_t v = vlog_new(V_PORT_DECL);
   vlog_set_subkind(v, *kind);
   vlog_set_ident(v, id);
   vlog_set_ident2(v, ext);
   vlog_set_type(v, *dt);
   vlog_set_loc(v, &state.last_loc);

   while (peek() == tLSQUARE)
      vlog_add_range(v, p_unpacked_dimension());

   add_type_dimensions(v, *dt);

   if (optional(tEQ))
      vlog_set_value(v, peek() == tTICK ? p_pattern_or_expression(v)
                     : p_constant_expression());

   vlog_add_decl(mod, v);
   vlog_symtab_put(symtab, v);

   if (*is_net && (*net != V_NET_WIRE || !is_implicit_data_type(*dt)))
      add_port_net(mod, v, *net);
   else if (*is_var)
      add_port_var(mod, v);
   else if (!*is_net && is_implicit_data_type(*dt))
      add_default_port_net(mod, v);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_loc(ref, CURRENT_LOC);
   vlog_set_ident(ref, id);
   vlog_set_ref(ref, v);

   vlog_add_port(mod, ref);
}

static void p_list_of_port_declarations(vlog_node_t mod)
{
   // ( [ { attribute_instance } ansi_port_declaration
   //   { , { attribute_instance } ansi_port_declaration } ] )

   BEGIN("list of port declarations");

   consume(tLPAREN);

   if (peek() != tRPAREN) {
      v_port_kind_t kind = V_PORT_REF;   // No direction yet
      vlog_net_kind_t net = V_NET_WIRE;
      bool is_net = false, is_var = false;
      vlog_node_t dt = NULL, iface = NULL;
      do {
         optional_attributes();
         p_ansi_port_declaration(mod, &kind, &net, &is_net, &is_var, &dt,
                                 &iface);
      } while (optional(tCOMMA));
   }

   consume(tRPAREN);
}

static void p_parameter_port_declaration(vlog_node_t mod, vlog_kind_t kind)
{
   // parameter_declaration
   //    | local_parameter_declaration
   //    | data_type list_of_param_assignments
   //    | type list_of_type_assignments

   BEGIN("parameter port declaration");

   switch (peek()) {
   case tPARAMETER:
      p_parameter_declaration(mod, true);
      break;
   case tLOCALPARAM:
      p_local_parameter_declaration(mod);
      break;
   case tTYPE:
      consume(tTYPE);
      p_list_of_type_assignments(mod, kind == V_PARAM_DECL);
      break;
   default:
      {
         vlog_node_t datatype = p_data_type();
         p_list_of_param_assignments(mod, datatype, kind, true);
      }
      break;
   }
}

static void p_parameter_port_list(vlog_node_t mod)
{
   // # ( list_of_param_assignments { , parameter_port_declaration } )
   //    | # ( parameter_port_declaration { , parameter_port_declaration } )
   //    | # ( )

   BEGIN("parameter port list");

   consume(tHASH);
   consume(tLPAREN);

   if (peek() != tRPAREN) {
      // The keyword applies until the next one
      vlog_kind_t kind = V_PARAM_DECL;
      do {
         if (peek() == tPARAMETER)
            kind = V_PARAM_DECL;
         else if (peek() == tLOCALPARAM)
            kind = V_LOCALPARAM;

         if (peek() == tID && !scan_type_identifier())
            p_list_of_param_assignments(mod, implicit_type(), kind, true);
         else
            p_parameter_port_declaration(mod, kind);
      } while(optional(tCOMMA));
   }

   consume(tRPAREN);
}

static void p_module_ansi_header(vlog_node_t mod)
{
   // { attribute_instance } module_keyword [ lifetime ] module_identifier
   //    { package_import_declaration } [ parameter_port_list ]
   ///   [ list_of_port_declarations ] ;

   EXTEND("module ANSI header");

   if (peek() == tLPAREN)
      p_list_of_port_declarations(mod);

   consume(tSEMI);

   vlog_set_loc(mod, CURRENT_LOC);
}

static vlog_node_t p_port_reference(void)
{
   // port_identifier constant_select

   BEGIN("port reference");

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, p_identifier());
   vlog_set_loc(v, CURRENT_LOC);

   if (optional(tLSQUARE)) {
      vlog_node_t first = p_constant_expression(), s;
      if (optional(tCOLON)) {
         s = vlog_new(V_PART_SELECT);
         vlog_set_subkind(s, V_RANGE_CONST);
         vlog_set_left(s, first);
         vlog_set_right(s, p_constant_expression());
      }
      else {
         s = vlog_new(V_BIT_SELECT);
         vlog_add_param(s, first);
      }

      consume(tRSQUARE);

      vlog_set_value(s, v);
      vlog_set_loc(s, CURRENT_LOC);
      return s;
   }

   return v;
}

static vlog_node_t p_port_expression(void)
{
   // port_reference | { port_reference { , port_reference } }

   BEGIN("port expression");

   if (!optional(tLBRACE))
      return p_port_reference();

   vlog_node_t v = vlog_new(V_CONCAT);

   do {
      vlog_add_param(v, p_port_reference());
   } while (optional(tCOMMA));

   consume(tRBRACE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_port(void)
{
   // [ port_expression ] | . port_identifier ( [ port_expression ] )

   BEGIN("port");

   port_expr_t pe = {};

   if (optional(tDOT)) {
      pe.name = p_identifier();

      consume(tLPAREN);

      if (peek() != tRPAREN)
         pe.expr = p_port_expression();

      consume(tRPAREN);
   }
   else if (!scan(tCOMMA, tRPAREN))
      pe.expr = p_port_expression();

   if (pe.expr != NULL && vlog_kind(pe.expr) == V_REF
       && (pe.name == NULL || pe.name == vlog_ident(pe.expr)))
      return pe.expr;

   // Connected when the directions in the body of the module are known
   pe.port = vlog_new(V_REF);
   vlog_set_ident(pe.port, default_label(pe.expr != NULL ? "port" : "null"));
   vlog_set_loc(pe.port, CURRENT_LOC);

   APUSH(port_exprs, pe);
   return pe.port;
}

static void check_port_name(vlog_node_t mod, vlog_node_t port)
{
   // A port without an explicit name can be in the list more than once,
   // see 1800-2023 section 23.2.2.1

   ident_t name = vlog_ident(port);
   bool found = false, explicit = false;

   for (int i = first_port_expr; i < port_exprs.count; i++) {
      if (port_exprs.items[i].port == port) {
         name = port_exprs.items[i].name;
         explicit = true;
      }
   }

   if (name == NULL)
      return;

   for (int i = first_port_expr; i < port_exprs.count; i++) {
      const port_expr_t *pe = &(port_exprs.items[i]);
      found |= pe->port != port && pe->name == name;
   }

   const int nports = vlog_ports(mod);
   for (int i = 0; i < nports && explicit; i++)
      found |= vlog_ident(vlog_port(mod, i)) == name;

   if (found)
      error_at(vlog_loc(port), "duplicate port name %pQ", name);
}

static void p_list_of_ports(vlog_node_t mod)
{
   // ( port { , port } )

   BEGIN("list of ports");

   consume(tLPAREN);

   do {
      vlog_node_t port = p_port();
      check_port_name(mod, port);
      vlog_add_port(mod, port);
   } while (optional(tCOMMA));

   consume(tRPAREN);
}

static void p_module_nonansi_header(vlog_node_t mod)
{
   // { attribute_instance } module_keyword [ lifetime ] module_identifier
   //    { package_import_declaration } [ parameter_port_list ] list_of_ports ;

   EXTEND("module non-ANSI header");

   p_list_of_ports(mod);

   consume(tSEMI);

   vlog_set_loc(mod, CURRENT_LOC);
}

static vlog_node_t p_modport_simple_port(v_port_kind_t kind)
{
   // port_identifier | . port_identifier ( [ expression ] )

   BEGIN("modport simple port");

   vlog_node_t v = vlog_new(V_PORT_DECL);
   vlog_set_subkind(v, kind);

   if (optional(tDOT)) {
      vlog_set_ident(v, p_identifier());

      consume(tLPAREN);

      if (peek() != tRPAREN)
         vlog_set_value(v, p_expression());

      consume(tRPAREN);
   }
   else {
      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_ident(ref, p_identifier());
      vlog_set_loc(ref, &state.last_loc);
      vlog_symtab_lookup(symtab, ref);

      vlog_set_ident(v, vlog_ident(ref));
      vlog_set_value(v, ref);
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_modport_tf_port(void)
{
   // tf_identifier | method_prototype

   BEGIN("modport task or function port");

   const bool is_prototype = scan(tTASK, tFUNCTION);
   if (is_prototype) {
      // The types are those in the declaration
      while (peek_nth(2) != tLPAREN && peek_nth(2) != tRPAREN
             && peek_nth(2) != tCOMMA && not_at_token(tRPAREN))
         consume(peek());
   }

   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, p_identifier());
   vlog_set_loc(v, &state.last_loc);

   // The subroutine can be declared later in the interface
   if (vlog_symtab_query(symtab, vlog_ident(v)) != NULL)
      vlog_symtab_lookup(symtab, v);
   else
      APUSH(modport_imports, v);

   if (is_prototype && optional(tLPAREN)) {
      for (int depth = 1; depth > 0 && peek() != tEOF; consume(peek())) {
         if (peek() == tLPAREN)
            depth++;
         else if (peek() == tRPAREN)
            depth--;
      }
   }

   return v;
}

static vlog_node_t p_modport_item(void)
{
   // modport_identifier ( modport_ports_declaration
   //   { , modport_ports_declaration } )

   BEGIN("modport item");

   vlog_node_t v = vlog_new(V_MODPORT);
   vlog_set_ident(v, p_identifier());
   vlog_set_loc(v, &state.last_loc);

   consume(tLPAREN);

   token_t dir = tEOF;
   do {
      optional_attributes();

      if (scan(tINPUT, tOUTPUT, tINOUT, tREF, tIMPORT, tEXPORT, tCLOCKING)) {
         dir = peek();
         consume(dir);
      }

      switch (dir) {
      case tINPUT:
         vlog_add_param(v, p_modport_simple_port(V_PORT_INPUT));
         break;
      case tOUTPUT:
         vlog_add_param(v, p_modport_simple_port(V_PORT_OUTPUT));
         break;
      case tINOUT:
      case tREF:
         vlog_add_param(v, p_modport_simple_port(V_PORT_INOUT));
         break;
      case tIMPORT:
         vlog_add_param(v, p_modport_tf_port());
         break;
      case tEXPORT:
      case tCLOCKING:
         parse_error(&state.last_loc, "sorry, %s is not supported in a modport",
                     dir == tEXPORT ? "export" : "clocking");
         drop_tokens_until(&state, tRPAREN);
         return v;
      default:
         one_of(tINPUT, tOUTPUT, tINOUT, tREF, tIMPORT);
         drop_tokens_until(&state, tRPAREN);
         return v;
      }
   } while (optional(tCOMMA));

   consume(tRPAREN);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_modport_declaration(vlog_node_t mod)
{
   // modport modport_item { , modport_item } ;

   BEGIN("modport declaration");

   consume(tMODPORT);

   do {
      vlog_node_t v = p_modport_item();
      vlog_add_decl(mod, v);
      vlog_symtab_put(symtab, v);
   } while (optional(tCOMMA));

   consume(tSEMI);
}

static vlog_node_t port_name_ref(vlog_node_t port, const loc_t *loc)
{
   vlog_node_t v = vlog_new(V_REF);
   vlog_set_ident(v, vlog_ident(port));
   vlog_set_ref(v, port);
   vlog_set_loc(v, loc);
   return v;
}

static void split_repeated_port(vlog_node_t mod, int nth)
{
   // A name may be more than once in the list of ports and the expressions
   // connected to these are then joined by the net in the module.  Replace
   // one of them by a new port with a connection to the first.

   vlog_node_t ref = vlog_port(mod, nth);
   if (!vlog_has_ref(ref))
      return;   // Was an earlier error

   vlog_node_t port = vlog_ref(ref);
   if (vlog_kind(port) != V_PORT_DECL || !vlog_has_type(port))
      return;

   // The data type may be in a separate net declaration
   vlog_node_t decl = vlog_has_ref(port) ? vlog_ref(port) : port;
   vlog_node_t dt = vlog_type(decl);
   if (vlog_ranges(decl) > 0 || vlog_kind(dt) != V_DATA_TYPE
       || vlog_has_type(dt) || vlog_ranges(dt) > 1) {
      parse_error(vlog_loc(ref), "sorry, port %pQ of this type cannot be "
                  "repeated in the list of ports", vlog_ident(port));
      return;
   }

   const v_port_kind_t kind = vlog_subkind(port);

   vlog_node_t new = vlog_new(V_PORT_DECL);
   vlog_set_subkind(new, kind);
   vlog_set_ident(new, ident_sprintf("%s#%d", istr(vlog_ident(port)), nth));
   vlog_set_ident2(new, vlog_ident2(port));
   vlog_set_type(new, dt);
   vlog_set_loc(new, vlog_loc(ref));

   vlog_add_decl(mod, new);
   add_port_net(mod, new, V_NET_WIRE);

   vlog_node_t join;
   if (kind == V_PORT_OUTPUT) {
      join = vlog_new(V_ASSIGN);
      vlog_set_ident(join, default_label("assign"));
      vlog_set_value(join, port_name_ref(port, vlog_loc(ref)));
   }
   else {
      join = vlog_new(V_GATE_INST);
      vlog_set_subkind(join, V_GATE_TRAN);
      vlog_set_ident(join, default_label("gate"));
      vlog_add_param(join, port_name_ref(port, vlog_loc(ref)));

      if (vlog_ranges(dt) > 0) {
         vlog_node_t r = vlog_range(dt, 0), dim = vlog_new(V_DIMENSION);
         vlog_set_subkind(dim, V_DIM_UNPACKED);
         vlog_set_left(dim, vlog_left(r));
         vlog_set_right(dim, vlog_right(r));
         vlog_set_loc(dim, vlog_loc(r));
         vlog_add_range(join, dim);
      }
   }

   vlog_set_target(join, port_name_ref(new, vlog_loc(ref)));
   vlog_set_loc(join, vlog_loc(ref));
   vlog_add_stmt(mod, join);

   vlog_set_ident(ref, vlog_ident(new));
   vlog_set_ref(ref, new);
}

static vlog_node_t last_bit(vlog_node_t expr, int first, const loc_t *loc)
{
   // Index of the leftmost bit of the expression or of the part of a
   // concatenation which starts at FIRST

   if (first > 0) {
      vlog_node_t part = vlog_new(V_CONCAT);
      vlog_set_loc(part, loc);

      const int nparams = vlog_params(expr);
      for (int i = first; i < nparams; i++)
         vlog_add_param(part, vlog_param(expr, i));

      expr = part;
   }

   vlog_node_t bits = vlog_new(V_SYS_FCALL);
   vlog_set_ident(bits, well_known(W_DLR_BITS));
   vlog_set_subkind(bits, V_SYSTF_BITS);
   vlog_add_param(bits, expr);
   vlog_set_loc(bits, loc);

   return make_binary(V_BINARY_MINUS, bits, make_number(1, loc), loc);
}

static vlog_node_t bits_type(vlog_node_t expr)
{
   // Type of a vector with the same size as the expression

   const loc_t *loc = vlog_loc(expr);

   vlog_node_t dim = vlog_new(V_DIMENSION);
   vlog_set_subkind(dim, V_DIM_PACKED);
   vlog_set_left(dim, last_bit(expr, 0, loc));
   vlog_set_right(dim, make_number(0, loc));
   vlog_set_loc(dim, loc);

   vlog_node_t type = logic_type();
   vlog_add_range(type, dim);
   vlog_set_loc(type, loc);
   return type;
}

static void join_nets(vlog_node_t mod, vlog_node_t target, vlog_node_t value)
{
   vlog_node_t v = vlog_new(V_ASSIGN);
   vlog_set_ident(v, default_label("assign"));
   vlog_set_target(v, target);
   vlog_set_value(v, value);
   vlog_set_loc(v, vlog_loc(target));

   vlog_add_stmt(mod, v);
}

static vlog_node_t internal_port_cb(vlog_node_t v, void *context)
{
   hash_t *nets = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t net = hash_get(nets, vlog_ref(v));
         if (net != NULL)
            vlog_set_ref(v, net);
      }
      return v;
   case V_PORT_DECL:
      return hash_get(nets, v) != NULL ? NULL : v;
   default:
      return v;
   }
}

static vlog_node_t port_declaration(vlog_node_t mod, ident_t id)
{
   const int ndecls = vlog_decls(mod);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(mod, i);
      if (vlog_kind(d) == V_PORT_DECL && vlog_ident(d) == id)
         return d;
   }

   return NULL;
}

static void connect_port_expression(vlog_node_t mod, port_expr_t *pe,
                                    hash_t *nets)
{
   // The names in the expression are nets or variables inside the module
   // which are connected to a new port, see 1800-2023 section 23.2.2.1

   vlog_node_t pieces = pe->expr;
   if (pieces != NULL && vlog_kind(pieces) != V_CONCAT) {
      pieces = vlog_new(V_CONCAT);
      vlog_set_loc(pieces, vlog_loc(pe->expr));
      vlog_add_param(pieces, pe->expr);
   }

   unsigned mask = 0;
   const int npieces = pieces != NULL ? vlog_params(pieces) : 0;
   for (int i = 0; i < npieces; i++) {
      vlog_node_t ref = vlog_param(pieces, i);
      if (vlog_kind(ref) != V_REF)
         ref = vlog_value(ref);

      vlog_node_t d = port_declaration(mod, vlog_ident(ref));
      if (d == NULL) {
         error_at(vlog_loc(ref), "no port declaration for %pQ",
                  vlog_ident(ref));
         return;
      }

      if (vlog_has_ref(d))
         ;
      else if (vlog_subkind(d) == V_PORT_OUTPUT
               && !is_implicit_data_type(vlog_type(d)))
         add_port_var(mod, d);
      else
         add_port_net(mod, d, V_NET_WIRE);

      vlog_node_t net = vlog_ref(d);
      if (vlog_has_unpacked_dims(net)) {
         error_at(vlog_loc(ref), "sorry, array %pQ cannot be used in a port "
                  "expression", vlog_ident(ref));
         return;
      }

      hash_put(nets, d, net);
      vlog_set_ref(ref, net);

      mask |= 1 << vlog_subkind(d);
   }

   v_port_kind_t kind = V_PORT_INOUT;
   if (mask == 1 << V_PORT_INPUT || mask == 0)
      kind = V_PORT_INPUT;
   else if (mask == 1 << V_PORT_OUTPUT)
      kind = V_PORT_OUTPUT;

   // The external name may be used for something else in the module
   ident_t id = vlog_ident(pe->port);
   if (pe->name != NULL) {
      bool used = false;
      const int ndecls = vlog_decls(mod);
      for (int i = 0; i < ndecls && !used; i++) {
         vlog_node_t d = vlog_decl(mod, i);
         used = vlog_has_ident(d) && vlog_ident(d) == pe->name;
      }

      if (!used)
         id = pe->name;
   }

   LOCAL_TEXT_BUF tb = tb_new();
   tb_istr(tb, pe->name ?: id);
   tb_upcase(tb);

   vlog_node_t port = vlog_new(V_PORT_DECL);
   vlog_set_subkind(port, kind);
   vlog_set_ident(port, id);
   vlog_set_ident2(port, ident_new(tb_get(tb)));
   vlog_set_type(port, pieces != NULL ? bits_type(pieces) : logic_type());
   vlog_set_loc(port, vlog_loc(pe->port));

   vlog_add_decl(mod, port);
   add_port_net(mod, port, V_NET_WIRE);

   vlog_set_ident(pe->port, pe->name ?: id);
   vlog_set_ref(pe->port, port);

   if (npieces == 0)
      return;

   for (int i = 0; i < npieces; i++) {
      vlog_node_t p = vlog_param(pieces, i);
      const loc_t *loc = vlog_loc(p);
      vlog_node_t name = vlog_kind(p) == V_REF ? p : vlog_value(p);
      vlog_node_t d = port_declaration(mod, vlog_ident(name));

      vlog_node_t select = port_name_ref(vlog_ref(port), loc);
      if (npieces > 1) {
         // The last name has the rightmost bits
         vlog_node_t part = vlog_new(V_PART_SELECT);
         vlog_set_subkind(part, V_RANGE_CONST);
         vlog_set_value(part, select);
         vlog_set_left(part, last_bit(pieces, i, loc));
         vlog_set_right(part, i + 1 == npieces ? make_number(0, loc)
                        : make_binary(V_BINARY_PLUS,
                                      last_bit(pieces, i + 1, loc),
                                      make_number(1, loc), loc));
         vlog_set_loc(part, loc);

         select = part;
      }

      switch (vlog_subkind(d)) {
      case V_PORT_INPUT:
         join_nets(mod, p, select);
         break;
      case V_PORT_OUTPUT:
         join_nets(mod, select, p);
         break;
      default:
         {
            vlog_node_t v = vlog_new(V_GATE_INST);
            vlog_set_subkind(v, V_GATE_TRAN);
            vlog_set_ident(v, default_label("gate"));
            vlog_add_param(v, p);
            vlog_set_target(v, select);
            vlog_set_loc(v, loc);

            vlog_node_t r = vlog_range(bits_type(p), 0);
            vlog_set_subkind(r, V_DIM_UNPACKED);
            vlog_add_range(v, r);

            vlog_add_stmt(mod, v);
         }
         break;
      }
   }
}

static void connect_port_expressions(vlog_node_t mod)
{
   if (port_exprs.count == first_port_expr)
      return;

   hash_t *nets = hash_new(16);

   for (int i = first_port_expr; i < port_exprs.count; i++) {
      port_expr_t *pe = &(port_exprs.items[i]);

      if (pe->expr != NULL && vlog_kind(pe->expr) == V_REF) {
         // Only a different name unless it is also used elsewhere
         ident_t id = vlog_ident(pe->expr);

         int uses = 0;
         for (int j = first_port_expr; j < port_exprs.count; j++) {
            if (port_exprs.items[j].expr != NULL)
               uses += in_port_expression(port_exprs.items[j].expr, id);
         }

         const int nports = vlog_ports(mod);
         for (int j = 0; j < nports; j++) {
            vlog_node_t p = vlog_port(mod, j);
            uses += p != pe->port && vlog_ident(p) == id;
         }

         vlog_node_t d = port_declaration(mod, id);
         if (d != NULL && uses == 1) {
            LOCAL_TEXT_BUF tb = tb_new();
            tb_istr(tb, pe->name);
            tb_upcase(tb);

            vlog_set_ident2(d, ident_new(tb_get(tb)));
            vlog_set_ident(pe->port, pe->name);
            vlog_set_ref(pe->port, d);
            continue;
         }
      }

      connect_port_expression(mod, pe, nets);
   }

   // A name which is also in the list of ports must remain a port
   const int nports = vlog_ports(mod);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_port(mod, i);
      if (vlog_has_ref(p))
         hash_delete(nets, vlog_ref(p));
   }

   vlog_rewrite(mod, NULL, internal_port_cb, nets);

   hash_free(nets);
}

static vlog_node_t p_module_or_interface(token_t start, token_t end)
{
   EXTEND(start == tINTERFACE ? "interface declaration"
          : start == tPROGRAM ? "program declaration" : "module declaration");

   const uint64_t save_scale = time_scale, save_prec = time_precision;

   vlog_node_t mod = vlog_new(V_MODULE);
   vlog_set_ival(mod, vlog_pack_time_scale(time_scale, time_precision));

   optional_attributes();

   consume(start);

   const bool is_interface = start == tINTERFACE;
   if (is_interface)
      vlog_set_flags(mod, VLOG_F_INTERFACE);
   else if (start == tPROGRAM)
      vlog_set_flags(mod, VLOG_F_PROGRAM);
   else if (unconnected_drive != 0)
      vlog_set_flags(mod, unconnected_drive);

   in_program = start == tPROGRAM;

   lifetime = 0;
   if (scan(tSTATIC, tAUTOMATIC))
      lifetime = p_lifetime();

   ident_t id, ext;
   p_external_identifier(&id, &ext);
   vlog_set_ident2(mod, id);

   vlog_set_loc(mod, &state.last_loc);

   vlog_node_t outer = module_depth > 0
      ? vlog_symtab_static_scope(symtab) : NULL;

   ident_t qual;
   if (outer != NULL) {
      qual = ident_prefix(vlog_ident(outer), ext, '.');
      vlog_set_flags(mod, VLOG_F_NESTED);
   }
   else
      qual = new_unit_name(id, ext);

   vlog_set_ident(mod, qual);

   if (module_depth++ == 0)
      module_names = hset_new(16);

   vlog_node_t save_module = module_node;
   module_node = mod;

   vlog_symtab_push(symtab, mod);

   const unsigned first_item = check_items.count;
   const unsigned first_import = modport_imports.count;

   const unsigned save_port_expr = first_port_expr;
   first_port_expr = port_exprs.count;

   const unsigned save_count = genblk_count;
   genblk_count = 0;

   while (peek() == tIMPORT)
      p_package_import_declaration(mod);

   if (peek() == tHASH) {
      p_parameter_port_list(mod);
      param_kind = V_LOCALPARAM;
   }

   const bool ansi = !(peek() == tLPAREN
                       && ((peek_nth(2) == tID
                            && peek_nth(3) != tID && peek_nth(3) != tSCOPE
                            && peek_nth(3) != tDOT)
                           || peek_nth(2) == tDOT || peek_nth(2) == tLBRACE
                           || peek_nth(2) == tCOMMA));
   if (ansi)
      p_module_ansi_header(mod);
   else
      p_module_nonansi_header(mod);

   while (not_at_token(end)) {
      switch (peek()) {
      case tMODPORT:
         if (!is_interface)
            parse_error(&state.last_loc, "a modport can only be declared in "
                        "an interface");
         p_modport_declaration(mod);
         break;
      default:
         p_module_item(mod);
         break;
      }
   }

   if (!ansi) {
      // The type of the net can be declared after the port
      const int ndecls = vlog_decls(mod);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(mod, i);
         if (vlog_kind(d) == V_PORT_DECL && !vlog_has_ref(d)
             && is_implicit_data_type(vlog_type(d)))
            add_default_port_net(mod, d);
      }

      const int nports = vlog_ports(mod);
      for (int i = 1; i < nports; i++) {
         ident_t name = vlog_ident(vlog_port(mod, i));
         for (int j = 0; j < i; j++) {
            if (vlog_ident(vlog_port(mod, j)) == name) {
               split_repeated_port(mod, i);
               break;
            }
         }
      }
   }

   for (int i = first_import; i < modport_imports.count; i++)
      vlog_symtab_lookup(symtab, modport_imports.items[i]);
   ATRIM(modport_imports, first_import);

   end_class_scope();
   process_checks(first_item);

   // The two can be declared in any order
   if (time_scale != save_scale && time_precision != save_prec
       && time_precision > time_scale)
      error_at(vlog_loc(mod), "the time precision cannot be larger than the "
               "time unit");

   time_scale = save_scale;
   time_precision = save_prec;

   consume(end);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (id != name)
         error_at(&state.last_loc, "'%s' does not match %s name '%s'",
                  istr(name), is_interface ? "interface"
                  : in_program ? "program" : "module", istr(id));
   }

   in_program = false;
   module_node = save_module;

   add_implicit_instances(mod);

   genblk_count = save_count;

   vlog_symtab_pop(symtab);

   connect_port_expressions(mod);
   ATRIM(port_exprs, first_port_expr);
   first_port_expr = save_port_expr;

   free_instances();

   if (--module_depth == 0) {
      hset_free(module_names);
      module_names = NULL;
   }

   return mod;
}

static vlog_node_t p_module_declaration(void)
{
   // module_nonansi_header [ timeunits_declaration ] { module_item }
   //      endmodule [ : module_identifier ]
   //   | module_ansi_header [ timeunits_declaration ] { non_port_module_item }
   //      endmodule [ : module_identifier ]
   //   | { attribute_instance } module_keyword [ lifetime ] module_identifier
   //      ( .* ) ; [ timeunits_declaration ] { module_item } endmodule
   //      [ : module_identifier ]
   //   | extern module_nonansi_header
   //   | extern module_ansi_header

   BEGIN("module declaration");

   return p_module_or_interface(tMODULE, tENDMODULE);
}

static vlog_node_t p_interface_declaration(void)
{
   // interface_nonansi_header [ timeunits_declaration ] { interface_item }
   //      endinterface [ : interface_identifier ]
   //   | interface_ansi_header [ timeunits_declaration ]
   //      { non_port_interface_item } endinterface [ : interface_identifier ]
   //   | { attribute_instance } interface interface_identifier ( .* ) ;
   //      [ timeunits_declaration ] { interface_item }
   //      endinterface [ : interface_identifier ]
   //   | extern interface_nonansi_header
   //   | extern interface_ansi_header

   BEGIN("interface declaration");

   return p_module_or_interface(tINTERFACE, tENDINTERFACE);
}

static void p_udp_port_list(vlog_node_t udp)
{
   // output_port_identifier , input_port_identifier { , input_port_identifier }

   BEGIN("UDP port list");

   vlog_node_t oref = vlog_new(V_REF);
   vlog_set_ident(oref, p_identifier());
   vlog_set_loc(oref, &state.last_loc);

   vlog_add_port(udp, oref);

   consume(tCOMMA);

   vlog_node_t iref = vlog_new(V_REF);
   vlog_set_ident(iref, p_identifier());
   vlog_set_loc(iref, &state.last_loc);

   vlog_add_port(udp, iref);

   while (optional(tCOMMA)) {
      vlog_node_t iref = vlog_new(V_REF);
      vlog_set_ident(iref, p_identifier());
      vlog_set_loc(iref, &state.last_loc);

      vlog_add_port(udp, iref);
   }
}

static vlog_node_t p_udp_nonansi_declaration(void)
{
   // { attribute_instance } primitive udp_identifier ( udp_port_list ) ;

   BEGIN("UDP non-ANSI declaration");

   vlog_node_t udp = vlog_new(V_PRIMITIVE);

   consume(tPRIMITIVE);

   ident_t id, ext;
   p_external_identifier(&id, &ext);
   vlog_set_ident2(udp, id);

   vlog_set_ident(udp, new_unit_name(id, ext));

   consume(tLPAREN);

   p_udp_port_list(udp);

   consume(tRPAREN);
   consume(tSEMI);

   vlog_set_loc(udp, CURRENT_LOC);
   return udp;
}

static void p_list_of_udp_port_identifiers(vlog_node_t udp, v_port_kind_t kind)
{
   // port_identifier { , port_identifier }

   BEGIN("list of UDP port identifiers");

   do {
      ident_t id, ext;
      p_external_identifier(&id, &ext);

      vlog_node_t p = vlog_new(V_PORT_DECL);
      vlog_set_subkind(p, kind);
      vlog_set_ident(p, id);
      vlog_set_ident2(p, ext);
      vlog_set_type(p, implicit_type());
      vlog_set_loc(p, &state.last_loc);

      vlog_add_decl(udp, p);
      vlog_symtab_put(symtab, p);
   } while (peek_nth(2) == tID && optional(tCOMMA));
}

static void p_udp_output_declaration(vlog_node_t udp, bool *has_reg)
{
   // { attribute_instance } output port_identifier
   //    | { attribute_instance } output reg port_identifier
   //         [ = constant_expression ]

   BEGIN("UDP output declaration");

   consume(tOUTPUT);

   const bool isreg = optional(tREG);

   ident_t id, ext;
   p_external_identifier(&id, &ext);

   vlog_node_t v = vlog_new(V_PORT_DECL);
   vlog_set_subkind(v, V_PORT_OUTPUT);
   vlog_set_ident(v, id);
   vlog_set_ident2(v, ext);
   vlog_set_loc(v, &state.last_loc);

   if (isreg) {
      vlog_set_type(v, logic_type());
      *has_reg = true;
   }
   else
      vlog_set_type(v, implicit_type());

   if (isreg && optional(tEQ))
      vlog_set_value(v, p_integral_number());

   vlog_add_decl(udp, v);
   vlog_symtab_put(symtab, v);
}

static void p_udp_input_declaration(vlog_node_t udp)
{
   // { attribute_instance } input list_of_udp_port_identifiers

   BEGIN("UDP input declaration");

   consume(tINPUT);

   p_list_of_udp_port_identifiers(udp, V_PORT_INPUT);
}

static vlog_node_t p_udp_reg_declaration(void)
{
   // { attribute_instance } reg variable_identifier

   BEGIN("UDP reg declaration");

   consume(tREG);

   ident_t id = p_identifier();

   vlog_node_t reg = vlog_new(V_VAR_DECL);
   vlog_set_loc(reg, &state.last_loc);
   vlog_set_ident(reg, id);
   vlog_set_type(reg, logic_type());

   return reg;
}

static void p_udp_port_declaration(vlog_node_t udp, bool *has_reg)
{
   // udp_output_declaration ; | udp_input_declaration ; | udp_reg_declaration ;

   BEGIN("UDP port declaration");

   switch (peek()) {
   case tOUTPUT:
      p_udp_output_declaration(udp, has_reg);
      break;
   case tINPUT:
      p_udp_input_declaration(udp);
      break;
   case tREG:
      {
         vlog_node_t v = p_udp_reg_declaration();
         vlog_add_decl(udp, v);
         vlog_symtab_put(symtab, v);
         *has_reg = true;
      }
      break;
   default:
      one_of(tOUTPUT, tINPUT, tREG);
      break;
   }

   consume(tSEMI);
}

static void p_udp_declaration_port_list(vlog_node_t udp, bool *has_reg)
{
   // udp_output_declaration , udp_input_declaration { , udp_input_declaration }

   BEGIN("UDP declaration port list");

   p_udp_output_declaration(udp, has_reg);

   consume(tCOMMA);

   do {
      p_udp_input_declaration(udp);
   } while (optional(tCOMMA));

   const int ndecls = vlog_decls(udp);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t p = vlog_decl(udp, i);
      if (vlog_kind(p) != V_PORT_DECL)
         continue;

      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_loc(ref, vlog_loc(p));
      vlog_set_ident(ref, vlog_ident(p));
      vlog_set_ref(ref, p);

      vlog_add_port(udp, ref);
   }
}

static vlog_node_t p_output_symbol(void)
{
   // 0 | 1 | x | X

   BEGIN("output symbol");

   vlog_node_t v = vlog_new(V_UDP_LEVEL);
   vlog_set_subkind(v, V_UDP_SYMBOL_OUTPUT);

   if (consume(tUDPLEVEL)) {
      switch (state.last_lval.i64) {
      case '0':
      case '1':
      case 'x':
      case 'X':
         vlog_set_ival(v, state.last_lval.i64);
         break;
      default:
         parse_error(&state.last_loc, "'%c' is not a valid output symbol",
                     (char)state.last_lval.i64);
         break;
      }
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_level_symbol(void)
{
   // 0 | 1 | x | X | ? | b | B

   BEGIN("level symbol");

   consume(tUDPLEVEL);

   vlog_node_t v = vlog_new(V_UDP_LEVEL);
   vlog_set_subkind(v, V_UDP_SYMBOL_INPUT);
   vlog_set_ival(v, state.last_lval.i64);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_next_state(void)
{
   // output_symbol | -

   BEGIN("next state");

   switch (peek()) {
   case tMINUS:
      consume(tMINUS);
      break;
   case tUDPLEVEL:
      return p_output_symbol();
   default:
      one_of(tUDPLEVEL, tMINUS);
   }

   vlog_node_t v = vlog_new(V_UDP_LEVEL);
   vlog_set_subkind(v, V_UDP_SYMBOL_OUTPUT);
   vlog_set_ival(v, '-');

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_edge_symbol(void)
{
   // r | R | f | F | p | P | n | N | *

   BEGIN("edge symbol");

   consume(tUDPEDGE);

   char left, right;
   switch (state.last_lval.i64) {
   case 'r': case 'R': left = '0'; right = '1'; break;
   case 'f': case 'F': left = '1'; right = '0'; break;
   case 'p': case 'P': left = '?'; right = '1'; break;
   case 'n': case 'N': left = '?'; right = '0'; break;
   case '*':           left = '?'; right = '?'; break;
   default: should_not_reach_here();
   }

   vlog_node_t lsym = vlog_new(V_UDP_LEVEL);
   vlog_set_ival(lsym, left);

   vlog_node_t rsym = vlog_new(V_UDP_LEVEL);
   vlog_set_ival(rsym, right);

   vlog_node_t v = vlog_new(V_UDP_EDGE);
   vlog_set_subkind(v, V_UDP_SYMBOL_INPUT);
   vlog_set_left(v, lsym);
   vlog_set_right(v, rsym);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static void p_level_input_list(vlog_node_t entry)
{
   // level_symbol { level_symbol }

   BEGIN("level input list");

   do {
      vlog_add_param(entry, p_level_symbol());
   } while (not_at_token(tCOLON));
}

static vlog_node_t p_edge_indicator(void)
{
   // ( level_symbol level_symbol ) | edge_symbol

   BEGIN("edge indicator");

   switch (peek()) {
   case tUDPEDGE:
      return p_edge_symbol();
   case tLPAREN:
      {
         consume(tLPAREN);

         vlog_node_t v = vlog_new(V_UDP_EDGE);
         vlog_set_left(v, p_level_symbol());
         vlog_set_right(v, p_level_symbol());

         consume(tRPAREN);

         vlog_set_loc(v, CURRENT_LOC);
         return v;
      }
      break;
   default:
      should_not_reach_here();
   }
}

static void p_seq_input_list(vlog_node_t entry)
{
   // level_input_list | edge_input_list

   BEGIN("sequential input list");

   bool have_edge = false;
   do {
      switch (peek()) {
      case tUDPEDGE:
      case tLPAREN:
         vlog_add_param(entry, p_edge_indicator());
         if (have_edge)
            parse_error(&state.last_loc, "a sequential input list may have at "
                        "most one edge indicator");
         have_edge = true;
         break;

      case tUDPLEVEL:
         vlog_add_param(entry, p_level_symbol());
         break;

      default:
         one_of(tUDPEDGE, tUDPIND, tUDPLEVEL);
         break;
      }
   } while (not_at_token(tCOLON));
}

static vlog_node_t p_combinational_entry(void)
{
   // level_input_list : output_symbol ;

   BEGIN("combinational entry");

   vlog_node_t v = vlog_new(V_UDP_ENTRY);
   p_level_input_list(v);

   consume(tCOLON);

   vlog_add_param(v, p_output_symbol());

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_combinational_body(void)
{
   // table combinational_entry { combinational_entry } endtable

   BEGIN("combinational UDP body");

   consume(tTABLE);

   scan_as_udp();

   vlog_node_t v = vlog_new(V_UDP_TABLE);
   vlog_set_subkind(v, V_UDP_COMB);
   vlog_set_ident(v, ident_new("combinational"));

   do {
      vlog_add_param(v, p_combinational_entry());
   } while (not_at_token(tENDTABLE));

   scan_as_verilog();

   consume(tENDTABLE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_sequential_entry(void)
{
   // seq_input_list : current_state : next_state ;

   BEGIN("sequential entry");

   vlog_node_t v = vlog_new(V_UDP_ENTRY);
   p_seq_input_list(v);

   consume(tCOLON);

   vlog_add_param(v, p_level_symbol());

   consume(tCOLON);

   vlog_add_param(v, p_next_state());

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_udp_initial_statement(void)
{
   // initial output_port_identifier = init_val ;

   BEGIN("UDP initial statement");

   consume(tINITIAL);

   vlog_node_t ref = vlog_new(V_REF);
   vlog_set_ident(ref, p_identifier());
   vlog_set_loc(ref, &state.last_loc);

   vlog_symtab_lookup(symtab, ref);

   consume(tEQ);

   vlog_node_t v = vlog_new(V_BASSIGN);
   vlog_set_target(v, ref);
   vlog_set_value(v, p_integral_number());

   consume(tSEMI);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_sequential_body(vlog_node_t udp)
{
   // [ udp_initial_statement ] table sequential_entry
   //     { sequential_entry } endtable

   BEGIN("sequential UDP body");

   vlog_node_t v = vlog_new(V_UDP_TABLE);
   vlog_set_subkind(v, V_UDP_SEQ);
   vlog_set_ident(v, ident_new("sequential"));

   vlog_node_t out = vlog_decl(udp, 0);
   if (peek() == tINITIAL)
      vlog_add_stmt(v, p_udp_initial_statement());
   else if (vlog_kind(out) == V_PORT_DECL && vlog_has_value(out)) {
      vlog_node_t ref = vlog_new(V_REF);
      vlog_set_ident(ref, vlog_ident(out));
      vlog_set_ref(ref, out);
      vlog_set_loc(ref, vlog_loc(out));

      vlog_node_t init = vlog_new(V_BASSIGN);
      vlog_set_target(init, ref);
      vlog_set_value(init, vlog_value(out));
      vlog_set_loc(init, vlog_loc(out));
      vlog_add_stmt(v, init);
   }

   consume(tTABLE);

   scan_as_udp();

   do {
      vlog_add_param(v, p_sequential_entry());
   } while (not_at_token(tENDTABLE));

   scan_as_verilog();

   consume(tENDTABLE);

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_udp_body(vlog_node_t udp, bool has_reg)
{
   // combinational_body | sequential_body

   BEGIN("UDP body");

   if (has_reg)
      return p_sequential_body(udp);
   else
      return p_combinational_body();
}

static vlog_node_t p_udp_ansi_declaration(bool *has_reg)
{
   // { attribute_instance } primitive udp_identifier
   //    ( udp_declaration_port_list ) ;

   BEGIN("UDP ANSI declaration");

   optional_attributes();

   vlog_node_t udp = vlog_new(V_PRIMITIVE);

   consume(tPRIMITIVE);

   ident_t id, ext;
   p_external_identifier(&id, &ext);
   vlog_set_ident2(udp, id);

   vlog_set_ident(udp, new_unit_name(id, ext));

   vlog_symtab_push(symtab, udp);

   consume(tLPAREN);

   p_udp_declaration_port_list(udp, has_reg);

   consume(tRPAREN);
   consume(tSEMI);

   vlog_set_loc(udp, CURRENT_LOC);
   return udp;
}

static vlog_node_t p_udp_declaration(void)
{
   // udp_nonansi_declaration udp_port_declaration { udp_port_declaration }
   //        udp_body endprimitive [ : udp_identifier ]
   //   | udp_ansi_declaration udp_body endprimitive [ : udp_identifier ]
   //   | extern udp_nonansi_declaration
   //   | extern udp_ansi_declaration
   //   | { attribute_instance } primitive udp_identifier ( .* ) ;
   //        { udp_port_declaration } udp_body endprimitive [ : udp_identifier ]

   BEGIN("UDP declaration");

   bool has_reg = false;
   vlog_node_t udp;
   if (peek_nth(4) == tID) {
      udp = p_udp_nonansi_declaration();

      vlog_symtab_push(symtab, udp);

      do {
         p_udp_port_declaration(udp, &has_reg);
      } while (not_at_token(tTABLE, tINITIAL));

      const int nports = vlog_ports(udp);
      for (int i = 0; i < nports; i++)
         vlog_symtab_lookup(symtab, vlog_port(udp, i));
   }
   else
      udp = p_udp_ansi_declaration(&has_reg);

   vlog_add_stmt(udp, p_udp_body(udp, has_reg));

   vlog_symtab_pop(symtab);

   consume(tENDPRIMITIVE);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (name != vlog_ident2(udp))
         parse_error(&state.last_loc, "'%s' does not match primitive name "
                     "'%s'", istr(name), istr(vlog_ident2(udp)));
   }

   return udp;
}

static void p_package_item(vlog_node_t parent)
{
   // package_or_generate_item_declaration | anonymous_program
   //   | package_export_declaration | timeunits_declaration

   BEGIN("package item");

   if (peek() == tEXPORT && peek_nth(2) != tSTRING)
      p_package_export_declaration(parent);
   else if (scan(tTIMEUNIT, tTIMEPREC))
      p_timeunits_declaration(parent);
   else
      p_package_or_generate_item_declaration(parent);
}

static vlog_node_t p_package_declaration(void)
{
   // { attribute_instance } package [ lifetime ] package_identifier ;
   //    [ timeunits_declaration ] { { attribute_instance } package_item }
   // endpackage [ : package_identifier ]

   BEGIN("package declaration");

   consume(tPACKAGE);

   param_kind = V_LOCALPARAM;

   lifetime = 0;
   if (scan(tSTATIC, tAUTOMATIC))
      lifetime = p_lifetime();

   vlog_node_t v = vlog_new(V_PACKAGE);

   ident_t id, ext;
   p_external_identifier(&id, &ext);
   vlog_set_ident2(v, id);

   vlog_set_ident(v, new_unit_name(id, ext));

   consume(tSEMI);

   vlog_symtab_push(symtab, v);

   const uint64_t save_scale = time_scale, save_prec = time_precision;

   while (not_at_token(tENDPACKAGE)) {
      optional_attributes();
      p_package_item(v);
   }

   end_class_scope();

   time_scale = save_scale;
   time_precision = save_prec;

   vlog_symtab_pop(symtab);

   consume(tENDPACKAGE);

   if (optional(tCOLON)) {
      ident_t name = p_identifier();
      if (id != name)
         error_at(&state.last_loc, "'%s' does not match package name '%s'",
                  istr(name), istr(id));
   }

   vlog_set_loc(v, CURRENT_LOC);
   return v;
}

static vlog_node_t p_program_declaration(void)
{
   // program_nonansi_header [ timeunits_declaration ] { program_item }
   //       endprogram [ : program_identifier ]
   //   | program_ansi_header [ timeunits_declaration ]
   //       { non_port_program_item }
   //   | { attribute_instance } program program_identifier ( .* ) ;
   //       [ timeunits_declaration ] { program_item } endprogram
   //       [ : program_identifier ]
   //   | extern program_nonansi_header
   //   | extern program_ansi_header

   BEGIN("program declaration");

   return p_module_or_interface(tPROGRAM, tENDPROGRAM);
}

static bool scan_package_item(void)
{
   if (peek() == tID) {
      // Declaration of a variable with a named type
      vlog_node_t ref = peek_reference();
      return peek_scope() || scan_queue_type()
         || (ref != NULL && is_data_type(ref));
   }

   return scan(tCLASS, tVIRTUAL, tTYPEDEF, tIMPORT, tEXPORT, tCHANDLE,
               tPARAMETER, tLOCALPARAM, tFUNCTION,
               tTASK, tPROPERTY, tSEQUENCE, tSEMI, tREG, tSTRUCT, tUNION,
               tENUM, tSVINT, tINTEGER, tSVREAL, tSHORTREAL, tREALTIME, tTIME,
               tEVENT, tVAR, tCONST, tSTATIC, tAUTOMATIC, tLOGIC, tBIT,
               tSHORTINT, tLONGINT, tBYTE, tSTRINGK, tTYPE, tWIRE, tUWIRE,
               tSUPPLY0, tSUPPLY1, tTRI, tTRI0, tTRI1, tTRIAND, tTRIOR,
               tTRIREG, tWAND, tWOR, tINTERCONNECT);
}

static vlog_node_t p_unit_scope(void)
{
   // Consecutive declarations in the compilation unit scope

   vlog_node_t v = vlog_new(V_NAMESPACE);
   vlog_set_loc(v, &state.last_loc);

   param_kind = V_LOCALPARAM;

   char hash[SHA_HEX_LEN];
   get_hex_hash(loc_file_str(&file_loc) ?: "", hash);

   ident_t name = ident_sprintf("%s$%d", hash, next_namespace++);
   vlog_set_ident(v, ident_prefix(lib_name(lib_work()), name, '.'));

   unit_node = v;

   do {
      p_package_item(v);
   } while (scan_package_item());

   end_class_scope();

   unit_node = NULL;

   vlog_symtab_resolve(symtab);

   vlog_set_loc(v, CURRENT_LOC);

   APUSH(namespaces, v);
   return v;
}

static vlog_node_t p_description(void)
{
   // module_declaration | udp_declaration | interface_declaration
   //   | program_declaration | package_declaration
   //   | { attribute_instance } package_item
   //   | { attribute_instance } bind_directive
   //   | config_declaration

   BEGIN("description");

   skip_over_attributes();

   if (scan_package_item())
      return p_unit_scope();

   switch (peek()) {
   case tMODULE:
      return p_module_declaration();
   case tINTERFACE:
      return p_interface_declaration();
   case tPRIMITIVE:
      return p_udp_declaration();
   case tPACKAGE:
      return p_package_declaration();
   case tPROGRAM:
      return p_program_declaration();
   case tBIND:
      {
         vlog_node_t v = vlog_new(V_NAMESPACE);
         vlog_set_ident(v, bind_unit_name());

         do {
            vlog_add_decl(v, p_bind_directive());
         } while (peek() == tBIND);

         vlog_set_loc(v, CURRENT_LOC);

         next_bind++;
         return v;
      }
   case tID:
      if (p_unsupported_item())
         ;
      else if (icmp(peek_ident(1), "config")) {
         p_identifier();
         parse_error(CURRENT_LOC, "sorry, configurations are not supported");

         while (not_at_token(tEOF)) {
            const bool last = peek() == tID
               && icmp(peek_ident(1), "endconfig");
            consume(peek());
            if (last)
               break;
         }

         if (optional(tCOLON))
            p_identifier();
      }
      else {
         expect(tPRIMITIVE, tMODULE, tINTERFACE, tPACKAGE, tPROGRAM, tCLASS,
                tTYPEDEF, tIMPORT, tPARAMETER, tLOCALPARAM, tFUNCTION, tTASK,
                tBIND);
         return NULL;
      }

      // Continue with the next description in the file
      p_directive_list();
      return peek() == tEOF ? NULL : p_description();
   default:
      expect(tPRIMITIVE, tMODULE, tINTERFACE, tPACKAGE, tPROGRAM, tCLASS, tTYPEDEF,
             tIMPORT, tPARAMETER, tLOCALPARAM, tFUNCTION, tTASK, tBIND);
      return NULL;
   }
}

static void p_timescale_compiler_directive(void)
{
   // `timescale time_unit / time_precision

   BEGIN("timescale compiler directive");

   consume(tTIMESCALE);

   uint64_t unit_value = 1, unit_scale = 1;
   switch (peek()) {
   case tUNSNUM:
      unit_value = p_unsigned_integer();
      unit_scale = p_time_unit();
      break;
   case tTIMELIT:
      p_time_literal(&unit_value, &unit_scale);
      break;
   default:
      one_of(tUNSNUM, tTIMELIT);
      break;
   }

   consume(tOVER);

   uint64_t prec_value = 1, prec_scale = 1;
   switch (peek()) {
   case tUNSNUM:
      prec_value = p_unsigned_integer();
      prec_scale = p_time_unit();
      break;
   case tTIMELIT:
      p_time_literal(&prec_value, &prec_scale);
      break;
   default:
      one_of(tUNSNUM, tTIMELIT);
      break;
   }

   set_timescale(unit_value, unit_scale, prec_value, prec_scale);
   have_timescale = true;
}

static void p_defaultnettype_compiler_directive(void)
{
   // `default_nettype wire | tri | tri0 | tri1 | wand | triand | wor
   //    | trior | trireg | uwire | none

   BEGIN("default_nettype directive");

   consume(tDEFNETTYPE);

   if (peek() == tID
       && icmp(state.tokenq[state.tokenq_tail].lval.ident, "none")) {
      // This is only a keyword in this directive
      consume(tID);
      implicit_kind = V_NET_NONE;
      return;
   }

   switch (peek()) {
   case tWIRE:
   case tTRI:
   case tTRI0:
   case tTRI1:
   case tWAND:
   case tTRIAND:
   case tWOR:
   case tTRIOR:
   case tTRIREG:
   case tUWIRE:
      implicit_kind = p_net_type();
      break;
   default:
      one_of(tWIRE, tTRI, tTRI0, tTRI1, tWAND, tTRIAND, tWOR, tTRIOR,
             tTRIREG, tUWIRE, tNONE);
      break;
   }
}

static void p_unconnected_drive_directive(void)
{
   // `unconnected_drive pull0 | pull1

   BEGIN("unconnected_drive directive");

   consume(tUNCTDRIVE);

   if (one_of(tPULL0, tPULL1) == tPULL1)
      unconnected_drive = VLOG_F_PULL1;
   else
      unconnected_drive = VLOG_F_PULL0;
}

static void p_nounconnected_drive_directive(void)
{
   // `nounconnected_drive

   BEGIN("nounconnected_drive directive");

   consume(tNOUNCTDRIVE);

   unconnected_drive = 0;
}

static void p_keywords_directive(void)
{
   // `begin_keywords "version_specifier"

   BEGIN("keywords directive");

   consume(tBEGINKEYWORDS);

   if (consume(tSTRING)) {
      vlog_version_t vers;
      if (parse_verilog_version(tb_get(state.last_lval.text), &vers))
         push_keywords(vers);
      else
         error_at(&state.last_loc, "\"%s\" is not a recognised Verilog or "
                  "System Verilog version", tb_get(state.last_lval.text));

      tb_free(state.last_lval.text);
   }
}

static void p_endkeywords_directive(void)
{
   // `end_keywords

   BEGIN("endkeywords directive");

   consume(tENDKEYWORDS);

   if (!pop_keywords())
      error_at(&state.last_loc, "`end_keywords directive without matching "
               "`begin_keywords");
}

static void p_resetall_directive(void)
{
   // `resetall

   BEGIN("resetall directive");

   consume(tRESETALL);

   implicit_kind = V_NET_WIRE;
   unconnected_drive = 0;
   time_scale = 1;
   time_precision = 0;
   have_timescale = false;
}

static void p_directive_list(void)
{
   BEGIN("directive list");

   for (;;) {
      switch (peek()) {
      case tDEFNETTYPE:
         p_defaultnettype_compiler_directive();
         break;
      case tTIMESCALE:
         p_timescale_compiler_directive();
         break;
      case tUNCTDRIVE:
         p_unconnected_drive_directive();
         break;
      case tNOUNCTDRIVE:
         p_nounconnected_drive_directive();
         break;
      case tBEGINKEYWORDS:
         p_keywords_directive();
         break;
      case tENDKEYWORDS:
         p_endkeywords_directive();
         break;
      case tRESETALL:
         p_resetall_directive();
         break;
      default:
         return;
      }
   }
}

typedef struct {
   ident_t name;
   bool    found;
} find_unit_name_t;

static void find_unit_name_cb(lib_t lib, ident_t ident, int kind, void *ctx)
{
   find_unit_name_t *params = ctx;
   if (ident == params->name)
      params->found = true;
}

static bool have_old_binds(void)
{
   // True if there were more bind directives in the file when it was
   // analysed before.  These must be removed from the library.

   find_unit_name_t params = { .name = bind_unit_name() };
   lib_walk_index(lib_work(), find_unit_name_cb, &params);
   return params.found;
}

static vlog_node_t empty_bind_unit(void)
{
   vlog_node_t v = vlog_new(V_NAMESPACE);
   vlog_set_ident(v, bind_unit_name());
   vlog_set_loc(v, &file_loc);

   next_bind++;
   return v;
}

static vlog_node_t end_of_file(void)
{
   if (skipped_count > 0) {
      LOCAL_TEXT_BUF tb = tb_new();
      if (skipped_reason != NULL)
         tb_printf(tb, "%s: %s", skipped_count > 1 ? ", the first one" : "",
                   skipped_reason);

      warn_at(&skipped_loc, "sorry, %u concurrent assertion%s in this file "
              "%s not checked%s", skipped_count, skipped_count > 1 ? "s" : "",
              skipped_count > 1 ? "are" : "is", tb_get(tb));
      skipped_count = 0;
   }

   if (opt_get_int(OPT_SINGLE_UNIT)) {
      // The declarations are visible in the files which follow
      vlog_symtab_resolve(symtab);
      unit_open = true;
      return NULL;
   }

   ACLEAR(namespaces);
   ACLEAR(port_exprs);

   free_templates();
   vlog_symtab_pop(symtab);
   vlog_symtab_free(symtab);
   symtab = NULL;
   return NULL;
}

static vlog_node_t p_source_text(void)
{
   // [ timeunits_declaration ] { description }

   BEGIN("source text");

   for (;;) {
      if (optional(tSEMI))
         continue;   // Null package item
      else if (scan(tTIMEUNIT, tTIMEPREC)) {
         // Only used without a `timescale directive, see 1800-2023
         // section 3.14.2.3
         const uint64_t save_scale = time_scale, save_prec = time_precision;
         p_timeunits_declaration(NULL);

         if (have_timescale) {
            time_scale = save_scale;
            time_precision = save_prec;
         }
         continue;
      }

      if (peek() == tEOF) {
         if (have_old_binds())
            return empty_bind_unit();

         discard_global_arena();
         return end_of_file();
      }

      vlog_node_t v = p_description();
      if (v == NULL || is_top_level(v))
         return v;
   }
}

vlog_node_t vlog_parse(void)
{
   state.n_correct = RECOVER_THRESH;
   param_kind = V_PARAM_DECL;

   for (int i = 0; i < ARRAY_LEN(atom_types); i++)
      atom_types[i] = NULL;

   scan_as_verilog();

   if (symtab == NULL) {
      symtab = vlog_symtab_new();
      vlog_symtab_push(symtab, NULL);   // Compilation unit scope
      vlog_symtab_poison(symtab, error_marker());
   }

   if (loc_invalid_p(&file_loc))
      file_loc = input_file_loc();

   p_directive_list();

   if (peek() == tEOF && !have_old_binds())
      return end_of_file();

   make_new_arena();

   if (unique_names != NULL) {
      hash_free(unique_names);
      unique_names = NULL;
   }

   return p_source_text();
}

void reset_verilog_parser(void)
{
   state.n_correct = RECOVER_THRESH;
   state.tokenq_head = state.tokenq_tail = 0;
   state.lex_fn = processed_yylex;
   state.error_fn = vlog_parse_error_cb;

   lifetime = 0;
   last_attr = NULL;
   loop_depth = 0;
   fork_depth = 0;
   clocked = NULL;
   recording = NULL;
   in_clocking = false;
   next_namespace = 1;
   next_bind = 1;
   skipped_count = 0;
   file_loc = LOC_INVALID;
   record_input(NULL);

   if (unit_open)
      return;   // This file is part of the same compilation unit

   reset_checks();

   implicit_kind = V_NET_WIRE;
   unconnected_drive = 0;
   ACLEAR(namespaces);
   time_scale = 1;
   time_precision = 0;
   have_timescale = false;

   free_templates();

   if (symtab != NULL) {
      vlog_symtab_free(symtab);
      symtab = NULL;
   }
}
