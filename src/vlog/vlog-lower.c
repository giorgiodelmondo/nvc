//
//  Copyright (C) 2023-2026  Nick Gasson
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
#include "hash.h"
#include "ident.h"
#include "mir/mir-node.h"
#include "mir/mir-unit.h"
#include "printf.h"
#include "rt/assert.h"
#include "rt/defs.h"
#include "rt/vassoc.h"
#include "thread.h"
#include "type.h"
#include "option.h"
#include "vlog/vlog-defs.h"
#include "vlog/vlog-dpi.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-util.h"
#include "vpi/vpi-model.h"
#include "vpi/vpi_user.h"

#include <assert.h>
#include <inttypes.h>
#include <float.h>
#include <string.h>
#include <stdlib.h>

typedef struct _gen_stack gen_stack_t;

typedef struct {
   mir_type_t  type;
   mir_stamp_t stamp;
   unsigned    size;
   mir_type_t  signal;
   mir_type_t  unpacked;
   unsigned    elemsz;
   bool        twostate;
   mir_type_t  real;      // Type of the number stored in this vector
} type_info_t;

typedef struct {
   mir_value_t obj;
   mir_value_t dst_offset;
   mir_value_t src_offset;
   mir_value_t count;
   mir_type_t  type;
   unsigned    size;
   unsigned    nelems;    // Greater than one for an array in local storage
} vlog_select_t;

typedef struct {
   mir_value_t var;
   mir_block_t body_bb;
} vlog_loop_t;

typedef struct {
   mir_value_t var;
   mir_block_t test_bb;
   mir_block_t exit_bb;
} vlog_each_t;

typedef struct {
   mir_block_t next_bb;   // Target of continue statement
   mir_block_t exit_bb;
} loop_info_t;

typedef struct {
   ident_t     name;
   mir_block_t exit_bb;
   mir_value_t mark;      // Set if there may be processes to terminate
   bool        is_task;   // Left by a return statement
   int64_t     number;    // Used by a disable statement
} block_info_t;

struct _gen_stack {
   gen_stack_t  *up;
   loop_info_t  *loop;
   block_info_t *block;
   cover_obj_t   cscope;
};

typedef struct {
   vlog_node_t node;
   mir_value_t value;
} saved_value_t;

typedef A(saved_value_t) saved_list_t;

typedef A(unsigned) pos_list_t;

typedef struct {
   vlog_shape_t       elem;     // Type of an element
   vlog_node_t        leaf;     // Type of the scalars or NULL for arrays
   const type_info_t *ti;
   unsigned           nelems;   // Number of scalars in an element
   int64_t            layout;   // See ARRAY_LAYOUT
   bool               part;     // Leaf is an array of the scalars
   vlog_node_t        dim;      // Has the type of the index if not NULL
   mir_value_t        assoc;    // Associative array with these elements
   mir_value_t        keys;     // Queue with the index of each element
} array_info_t;

typedef struct {
   vlog_shape_t shape;     // Has no declaration if this is not an array
   vlog_shape_t elem;
   vlog_node_t  dim;       // Dimension of a dynamic array or queue
   unsigned     size;      // Number of elements of other arrays
   bool         dynamic;
} array_type_t;

typedef struct {
   mir_value_t data;    // Pointer to the first scalar
   mir_value_t count;
   mir_value_t limit;   // Number of elements which can be written
} open_array_t;

typedef struct _vlog_gen vlog_gen_t;

typedef struct {
   vlog_gen_t      *parent;
   vlog_node_t      node;
   gen_stack_t     *stack;     // Blocks around the fork
   A(block_info_t) targets;    // Blocks which are left from inside it
} fork_info_t;

typedef struct {
   vlog_node_t node;
   unsigned    depth;   // Number of clock ticks
   mir_value_t ring;    // Values at the last ticks
   mir_value_t pos;     // Index of the oldest one
   mir_value_t last;    // Time of the last tick if this must be tested
} sample_info_t;

struct _vlog_gen {
   mir_unit_t    *mu;
   mir_context_t *mir;
   ihash_t       *temps;
   mir_block_t    exit;
   bool           constfunc;
   bool           deferred;
   hset_t        *shared;     // Local variables used in a fork
   fork_info_t   *fork;       // Set for a process started by a fork
   saved_list_t   saved;        // Values of expressions evaluated earlier
   unsigned       nforks;
   vlog_node_t    armed;        // Event control enabled once on reset
   vlog_node_t    skipped;      // Event control which does not wait at start
   mir_block_t    first;        // Start of the statement after it
   hash_t        *statics;      // Variables of a subroutine in a package
   const type_info_t *real_bits[2];   // See vlog_real_bits_info
   type_info_t   *handle;       // Address of a dynamic array
   bool           write;        // Select is the target of an assignment
   bool           want_owner;
   mir_value_t    owner;        // Array which has the selected element
   bool           quiet;        // Element is read before it is assigned
   bool           no_alloc;     // Do not add an element to select it
   bool           sampled;      // Use values before this time step
   mir_block_t    null_bb;      // Target for a null object if set
   A(sample_info_t) samples;
};

typedef struct {
   vlog_gen_t *g;
   bool        found;
} captured_arg_t;

typedef A(vlog_node_t) node_list_t;

typedef struct {
   hset_t      *seen;      // Functions, referenced and local declarations
   node_list_t  refs;
   node_list_t  funcs;
   bool         in_func;
   bool         reject;
} find_inputs_t;

typedef struct {
   vlog_gen_t  *g;
   hset_t      *seen;      // Declarations of the signals
   node_list_t  samples;
   node_list_t  checks;
   node_list_t  exprs;
   vlog_node_t  bad;       // Reference which cannot be sampled
} find_checks_t;

#define MAX_CAPTURE 50   // Limited by the number of arguments
#define MAX_SIGNAL_BYTES (UINT32_C(3) << 28)

static void vlog_lower_locals(vlog_gen_t *g, vlog_node_t v);
static void vlog_lower_sensitivity(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_min_time(vlog_gen_t *g, mir_value_t a,
                                       mir_value_t b);

typedef enum {
   NOEDGE = 0x0,
   POSEDGE = 0x1,
   NEGEDGE = 0x2,
   ANYEDGE = 0x3,
} vlog_edge_t;

#define PUSH_DEBUG_INFO(mu, v)                                          \
   __attribute__((cleanup(_mir_pop_debug_info), unused))                \
   const mir_saved_loc_t _old_loc =                                     \
      _mir_push_debug_info((mu), vlog_loc((v)));

static void vlog_lower_stmt(vlog_gen_t *g, vlog_node_t s, gen_stack_t *gs);
static void vlog_lower_stmts(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs);
static void vlog_lower_static_local(vlog_gen_t *g, vlog_node_t d,
                                    const type_info_t *ti, int nelems);
static void vlog_lower_func_decl(mir_unit_t *mu, object_t *obj);
static void vlog_lower_task_decl(mir_unit_t *mu, object_t *obj);
static mir_value_t vlog_lower_rvalue(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_with_context(vlog_gen_t *g, vlog_node_t v,
                                           mir_type_t context);
static mir_value_t vlog_widen_vector(vlog_gen_t *g, mir_value_t value,
                                     mir_type_t context);
static mir_type_t vlog_assign_context(vlog_gen_t *g, mir_type_t type,
                                      vlog_node_t v);
static mir_value_t vlog_lower_as_type(vlog_gen_t *g, vlog_node_t v,
                                      mir_type_t type);
static mir_value_t vlog_lower_as_object(vlog_gen_t *g, vlog_node_t v,
                                        const type_info_t *ti);
static mir_value_t vlog_lower_assign_cast(vlog_gen_t *g, vlog_node_t target,
                                          mir_type_t type, mir_value_t value);
static mir_value_t vlog_lower_default_value(vlog_gen_t *g,
                                            const type_info_t *ti);
static mir_value_t vlog_lower_type_default(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_rvalue_select(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_dynamic(vlog_gen_t *g, vlog_node_t v,
                                      bool borrow);
static mir_value_t vlog_lower_to_array(vlog_gen_t *g, const array_type_t *to,
                                       vlog_node_t v, bool borrow);
static mir_value_t vlog_lower_array_method(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_func_call(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_operator_assignment(vlog_gen_t *g,
                                                  vlog_node_t v);
static mir_value_t vlog_compare_arrays(vlog_gen_t *g, vlog_node_t where,
                                       vlog_binary_t op, vlog_node_t dim,
                                       vlog_shape_t elem, mir_value_t left,
                                       mir_value_t right);
static mir_value_t vlog_compare_elements(vlog_gen_t *g, vlog_node_t where,
                                         vlog_binary_t op,
                                         const array_info_t *info,
                                         mir_value_t left, mir_value_t right);
static mir_value_t vlog_assign_variable(vlog_gen_t *g, vlog_node_t target,
                                        mir_value_t value, vlog_node_t rhs);
static void vlog_save_indexes(vlog_gen_t *g, vlog_node_t v);
static vlog_select_t vlog_lower_select(vlog_gen_t *g, vlog_node_t v);
static bool vlog_has_mixed_members(vlog_gen_t *g, vlog_node_t v);
static bool vlog_holds_arrays(vlog_node_t v);
static mir_value_t vlog_scope_context(vlog_gen_t *g, vlog_node_t d);
static mir_value_t vlog_class_table(vlog_gen_t *g, vlog_node_t class);
static mir_value_t vlog_table_entry(vlog_gen_t *g, mir_value_t table,
                                    unsigned pos);
static mir_value_t vlog_element_ref(vlog_gen_t *g, mir_value_t array,
                                    mir_value_t pos);
static mir_value_t vlog_object_table(vlog_gen_t *g, vlog_node_t class,
                                     mir_value_t context);
static bool vlog_has_side_effects(vlog_node_t v);
static bool vlog_is_twostate(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_test(vlog_gen_t *g, mir_value_t value);
static mir_value_t vlog_lower_known_bits(vlog_gen_t *g, mir_value_t value);
static mir_value_t vlog_lower_vector_binary(vlog_gen_t *g, vlog_binary_t binop,
                                            mir_value_t left, mir_value_t right,
                                            mir_type_t context);
static void vlog_lower_deferred(mir_unit_t *mu, object_t *obj);
static mir_value_t vlog_lower_sys_tfcall(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_lower_string(vlog_gen_t *g, vlog_node_t v);
static mir_value_t vlog_compare_strings(vlog_gen_t *g, vlog_binary_t subk,
                                        mir_value_t left, mir_value_t right);
static mir_value_t vlog_cast_unsigned(vlog_gen_t *g, mir_value_t value);
static void vlog_lower_cleanup(vlog_gen_t *g);
static bool vlog_leave_fork(vlog_gen_t *g, vlog_node_t v, ident_t name);

static mir_type_t vlog_shortreal_type(vlog_gen_t *g)
{
   return mir_real_type(g->mu, -FLT_MAX, FLT_MAX);
}

static bool vlog_is_shortreal(vlog_gen_t *g, mir_type_t type)
{
   return !mir_is_null(type)
      && mir_get_class(g->mu, type) == MIR_TYPE_REAL
      && mir_equals(type, vlog_shortreal_type(g));
}

static mir_type_t vlog_twostate_type(vlog_gen_t *g, unsigned size,
                                     bool issigned)
{
   // Two-state vectors longer than 64 bits are not implemented and are
   // stored as four-state
   if (size <= 64)
      return mir_vec2_type(g->mu, size, issigned);
   else
      return mir_vec4_type(g->mu, size, issigned);
}

static bool vlog_is_event_type(vlog_node_t v)
{
   // True if the type of a declaration is the named event type

   vlog_node_t type = vlog_get_type(v);
   return type != NULL && vlog_kind(type) == V_DATA_TYPE
      && vlog_subkind(type) == DT_EVENT;
}

static bool vlog_is_vector_type(vlog_node_t v)
{
   // True if values of the type can be stored in a vector

   vlog_node_t type = vlog_get_type(v);
   switch (vlog_kind(type)) {
   case V_STRUCT_DECL:
   case V_UNION_DECL:
   case V_ENUM_DECL:
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      return true;   // Members are checked separately
   case V_DATA_TYPE:
      if (vlog_has_type(type))
         return vlog_is_vector_type(vlog_type(type));

      switch (vlog_subkind(type)) {
      case DT_LOGIC:
      case DT_IMPLICIT:
      case DT_INTEGER:
      case DT_TIME:
      case DT_BIT:
      case DT_INT:
      case DT_SHORTINT:
      case DT_LONGINT:
      case DT_BYTE:
      case DT_STRING:
      case DT_SEMAPHORE:
      case DT_MAILBOX:
      case DT_PROCESS:
      case DT_CHANDLE:
      case DT_REAL:
      case DT_SHORTREAL:
         return true;
      default:
         return false;
      }
   default:
      return false;
   }
}

static unsigned vlog_type_size(vlog_node_t v)
{
   const unsigned size = vlog_size(v);
   if (size == VLOG_SIZE_MAX)
      fatal_at(vlog_loc(v), "sorry, this type is larger than the maximum "
               "supported %u bits", MAX_SIGNAL_BYTES);

   return size;
}

static const type_info_t *vlog_type_info(vlog_gen_t *g, vlog_node_t v)
{
   const vlog_kind_t kind = vlog_kind(v);
   const bool dynamic = kind == V_TYPE_DECL && vlog_has_dynamic_dims(v);
   if (!dynamic && (kind == V_TYPE_DECL || kind == V_ENUM_DECL))
      return vlog_type_info(g, vlog_type(v));

   type_info_t *ti = mir_get_priv(g->mu, v);
   if (ti != NULL)
      return ti;

   ti = mir_malloc(g->mu, sizeof(type_info_t));
   ti->stamp  = MIR_NULL_STAMP;
   ti->type   = MIR_NULL_TYPE;
   ti->signal = MIR_NULL_TYPE;
   ti->size   = 0;
   ti->elemsz = 0;
   ti->twostate = false;
   ti->real   = MIR_NULL_TYPE;

   mir_put_priv(g->mu, v, ti);

   switch (kind) {
   case V_DATA_TYPE:
      break;
   case V_TYPE_DECL:
      // Addresses of one or more dynamic arrays
      ti->size     = vlog_type_size(v);
      ti->type     = vlog_twostate_type(g, ti->size, false);
      ti->twostate = true;
      return ti;
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const bool packed = !!(vlog_flags(v) & VLOG_F_PACKED);
         if (!packed && kind == V_UNION_DECL)
            fatal_at(vlog_loc(v), "sorry, unpacked union types are not "
                     "supported");

         mir_type_t t_unpacked_logic = mir_int_type(g->mu, 0, 3);
         mir_type_t t_logic_signal = mir_signal_type(g->mu, t_unpacked_logic);

         const bool issigned = !!(vlog_flags(v) & VLOG_F_SIGNED);

         // Two-state only if every member is, see 1800-2023 section 7.2.1
         const int ndecls = vlog_decls(v);

         for (int i = 0; i < ndecls && !packed; i++) {
            vlog_node_t d = vlog_decl(v, i);
            if (!vlog_is_vector_type(vlog_type(d)))
               fatal_at(vlog_loc(d), "sorry, member %pQ of an unpacked "
                        "structure cannot have this type", vlog_ident(d));
         }

         // See 1800-2023 section 7.3.1
         for (int i = 1; i < ndecls && kind == V_UNION_DECL; i++) {
            vlog_node_t d0 = vlog_decl(v, 0), d = vlog_decl(v, i);
            const unsigned w0 = vlog_width(d0), w = vlog_width(d);
            if (w != w0)
               fatal_at(vlog_loc(d), "member %pQ of a packed union has %u "
                        "bits but %pQ has %u", vlog_ident(d), w,
                        vlog_ident(d0), w0);
         }

         ti->twostate = ndecls > 0;
         for (int i = 0; i < ndecls && ti->twostate; i++) {
            vlog_node_t d = vlog_decl(v, i);
            ti->twostate = vlog_type_info(g, vlog_type(d))->twostate;
         }

         ti->size     = vlog_type_size(v);
         ti->type     = ti->twostate
            ? vlog_twostate_type(g, ti->size, issigned)
            : mir_vec4_type(g->mu, ti->size, issigned);
         ti->unpacked = t_unpacked_logic;
         ti->signal   = t_logic_signal;
         ti->elemsz   = 1;
         return ti;
      }
   case V_CLASS_DECL:
   case V_VIRTUAL_TYPE:
      {
         // Address of the object
         ti->type     = mir_vec2_type(g->mu, 64, false);
         ti->size     = 64;
         ti->twostate = true;
         ti->unpacked = mir_int_type(g->mu, 0, 3);
         ti->signal   = mir_signal_type(g->mu, ti->unpacked);
         ti->elemsz   = 1;
         return ti;
      }
   case V_PORT_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      if (vlog_has_dynamic_dims(vlog_type(v)))
         fatal_at(vlog_loc(v), "sorry, dynamic arrays, queues and associative "
                  "arrays are not supported for %s",
                  kind == V_PORT_DECL ? "ports" : "parameters");
      // Fall-through
   default:
      CANNOT_HANDLE(v);
   }

   data_type_t dt = vlog_subkind(v);
   if ((dt == DT_REAL || dt == DT_SHORTREAL) && vlog_is_array(v))
      dt = DT_BIT;   // Array: see vlog_element_info

   switch (dt) {
   case DT_REAL:
      ti->twostate = true;
      ti->size   = 1;
      ti->type   = ti->unpacked = mir_real_type(g->mu, -DBL_MAX, DBL_MAX);
      ti->signal = mir_signal_type(g->mu, ti->type);
      ti->elemsz = sizeof(double);
      return ti;
   case DT_SHORTREAL:
      // Stored in double precision but every value is rounded, see
      // vlog_lower_cast
      ti->twostate = true;
      ti->size   = 1;
      ti->type   = ti->unpacked = vlog_shortreal_type(g);
      ti->signal = mir_signal_type(g->mu, ti->type);
      ti->elemsz = sizeof(double);
      return ti;
   default:
      break;   // Vector type
   }

   mir_type_t t_unpacked_logic = mir_int_type(g->mu, 0, 3);
   mir_type_t t_logic_signal = mir_signal_type(g->mu, t_unpacked_logic);

   ti->unpacked = t_unpacked_logic;
   ti->signal   = t_logic_signal;
   ti->elemsz   = 1;

   const bool issigned = !!(vlog_flags(v) & VLOG_F_SIGNED);

   switch (dt) {
   case DT_LOGIC:
   case DT_IMPLICIT:
   case DT_INTEGER:
   case DT_TIME:
      ti->size = vlog_type_size(v);
      ti->type = mir_vec4_type(g->mu, ti->size, issigned);
      break;
   case DT_BIT:
   case DT_INT:
   case DT_SHORTINT:
   case DT_LONGINT:
   case DT_BYTE:
   case DT_EVENT:   // Changes value when triggered
   case DT_SEMAPHORE:   // Number of the object
   case DT_MAILBOX:
   case DT_PROCESS:
   case DT_CHANDLE:     // Address
      ti->twostate = true;
      ti->size = vlog_type_size(v);
      ti->type = vlog_twostate_type(g, ti->size, issigned);
      break;
   case DT_STRING:
      ti->twostate = true;
      ti->size = vlog_type_size(v);
      ti->type = ti->size == 32
         ? mir_vstring_type(g->mu) : vlog_twostate_type(g, ti->size, false);
      break;
   default:
      CANNOT_HANDLE(v);
   }

   return ti;
}

static const type_info_t *vlog_handle_info(vlog_gen_t *g)
{
   // A variable for a dynamic array has the address of the object

   if (g->handle == NULL) {
      type_info_t *ti = mir_malloc(g->mu, sizeof(type_info_t));
      ti->stamp    = MIR_NULL_STAMP;
      ti->type     = mir_vec2_type(g->mu, 64, false);
      ti->signal   = MIR_NULL_TYPE;
      ti->unpacked = MIR_NULL_TYPE;
      ti->size     = 64;
      ti->elemsz   = 0;
      ti->twostate = true;

      g->handle = ti;
   }

   return g->handle;
}

static const type_info_t *vlog_real_bits_info(vlog_gen_t *g, bool is_short)
{
   // Storage for a real number in a structure or array: these are parts of
   // a vector so the number is replaced by its bits

   if (g->real_bits[is_short] != NULL)
      return g->real_bits[is_short];

   type_info_t *ti = mir_malloc(g->mu, sizeof(type_info_t));
   ti->stamp    = MIR_NULL_STAMP;
   ti->size     = 64;
   ti->type     = vlog_twostate_type(g, ti->size, false);
   ti->unpacked = mir_int_type(g->mu, 0, 3);
   ti->signal   = mir_signal_type(g->mu, ti->unpacked);
   ti->elemsz   = 1;
   ti->twostate = true;
   ti->real     = is_short ? vlog_shortreal_type(g) : mir_double_type(g->mu);

   return (g->real_bits[is_short] = ti);
}

static bool vlog_is_short_type(vlog_node_t v)
{
   vlog_node_t dt = vlog_get_type(v);
   while (dt != NULL && vlog_kind(dt) == V_DATA_TYPE && vlog_has_type(dt))
      dt = vlog_get_type(vlog_type(dt));

   return dt != NULL && vlog_kind(dt) == V_DATA_TYPE
      && vlog_subkind(dt) == DT_SHORTREAL;
}

static const type_info_t *vlog_element_info(vlog_gen_t *g, vlog_node_t dt)
{
   // Storage for a member of a structure or an element of an array

   const type_info_t *ti = vlog_type_info(g, dt);
   if (mir_get_class(g->mu, ti->type) == MIR_TYPE_REAL)
      return vlog_real_bits_info(g, vlog_is_shortreal(g, ti->type));
   else
      return ti;
}

static const type_info_t *vlog_decl_info(vlog_gen_t *g, vlog_node_t d)
{
   // Storage for each element of a variable or port

   switch (vlog_kind(d)) {
   case V_VAR_DECL:
   case V_LOCAL_DECL:
      if (vlog_has_dynamic_dims(d))
         return vlog_handle_info(g);
      // Fall-through
   case V_NET_DECL:
   case V_PORT_DECL:
   case V_PARAM_DECL:
   case V_LOCALPARAM:
      if (vlog_ranges(d) > 0)
         return vlog_element_info(g, vlog_type(d));
      // Fall-through
   default:
      return vlog_type_info(g, vlog_type(d));
   }
}

static bool vlog_is_real_element(vlog_node_t v)
{
   // True for a single real number, possibly inside an array or structure

   return vlog_is_real(v) && !vlog_is_array(v);
}

static mir_value_t vlog_new_shared(vlog_gen_t *g, mir_value_t var,
                                   mir_type_t type, unsigned nelems)
{
   mir_value_t count = MIR_NULL_VALUE;
   if (nelems > 1)
      count = mir_const(g->mu, mir_offset_type(g->mu), nelems);

   mir_value_t new = mir_build_new(g->mu, type, MIR_NULL_STAMP, count);
   mir_value_t ptr = mir_build_all(g->mu, new);
   mir_build_store(g->mu, var, ptr);
   return ptr;
}

static bool vlog_is_shared(vlog_gen_t *g, vlog_node_t d)
{
   return g->shared != NULL && hset_contains(g->shared, d);
}

static mir_value_t vlog_add_local(vlog_gen_t *g, vlog_node_t d,
                                  const type_info_t *ti, unsigned nelems,
                                  mir_var_flags_t flags)
{
   // Returns a pointer to the storage for a local variable.  Variables
   // which are used by the processes of a fork are allocated on the heap
   // as these may still run after the block is left and there may be
   // several copies of an automatic variable at the same time.

   ident_t name = vlog_ident(d);
   mir_type_t type = ti->type;

   if (vlog_is_shared(g, d)) {
      mir_type_t t_pointer = mir_pointer_type(g->mu, type);
      mir_value_t var = mir_add_var(g->mu, t_pointer, MIR_NULL_STAMP, name, 0);
      mir_put_object(g->mu, d, var);

      return vlog_new_shared(g, var, type, nelems);
   }

   if (nelems > 1)
      type = mir_carray_type(g->mu, nelems, ti->type);

   mir_value_t var = mir_add_var(g->mu, type, ti->stamp, name, flags);
   mir_put_object(g->mu, d, var);
   return var;
}

static vlog_node_t vlog_package_subr(vlog_gen_t *g, vlog_node_t d)
{
   // The subroutine that declares D if this is stored in the package

   for (; g != NULL; g = g->fork ? g->fork->parent : NULL) {
      if (g->statics != NULL) {
         vlog_node_t tf = hash_get(g->statics, d);
         if (tf != NULL)
            return tf;
      }
   }

   return NULL;
}

static mir_value_t vlog_link_package_var(vlog_gen_t *g, vlog_node_t d,
                                         ident_t name, mir_type_t type)
{
   // There is a single copy of the variables in a package that can be used
   // from any instance

   if (mir_get_kind(g->mu) == MIR_UNIT_THUNK || g->constfunc)
      fatal_at(vlog_loc(d), "variable %pQ of a package cannot be used in a "
               "constant expression", vlog_ident(d));

   ident_t unit = vlog_package_unit(vlog_package_of(d));
   mir_value_t context = mir_build_link_package(g->mu, unit);
   return mir_build_link_var(g->mu, context, name, type);
}

static mir_value_t vlog_link_package_local(vlog_gen_t *g, vlog_node_t d)
{
   vlog_node_t tf = vlog_package_subr(g, d);
   assert(tf != NULL);

   const type_info_t *ti = vlog_decl_info(g, d);
   const int nelems = vlog_kind(d) == V_LOCAL_DECL ? vlog_size(d) : 1;

   mir_type_t type = ti->type;
   if (nelems > 1)
      type = mir_carray_type(g->mu, nelems, ti->type);

   ident_t name = ident_prefix(vlog_ident(tf), vlog_ident(d), '.');
   return vlog_link_package_var(g, d, name, type);
}

static mir_value_t vlog_get_local(vlog_gen_t *g, vlog_node_t d)
{
   // The pointer to a shared variable must be loaded again after the
   // process has been suspended

   int hops;
   mir_value_t var = mir_search_object(g->mu, d, &hops);
   if (mir_is_null(var))
      return vlog_link_package_local(g, d);

   if (hops > 0)
      return mir_build_var_upref(g->mu, hops, var.id);   // Static variable
   else if (mir_points_to(g->mu, var, MIR_TYPE_POINTER)
       || mir_points_to(g->mu, var, MIR_TYPE_SIGNAL))
      return mir_build_load(g->mu, var);
   else
      return var;
}

static bool vlog_is_static_local(vlog_gen_t *g, vlog_node_t d)
{
   // True if a variable, argument or the result of a subroutine is stored
   // in the instance

   int hops;
   if (mir_is_null(mir_search_object(g->mu, d, &hops)))
      return vlog_package_subr(g, d) != NULL;
   else
      return hops > 0;
}

static mir_value_t vlog_get_temp(vlog_gen_t *g, mir_type_t type)
{
   if (g->temps == NULL)
      g->temps = ihash_new(16);
   else {
      mir_value_t exist = { .bits = (uintptr_t)ihash_get(g->temps, type.bits) };
      if (!mir_is_null(exist))
         return exist;
   }

   mir_value_t temp = mir_add_var(g->mu, type, MIR_NULL_STAMP,
                                  ident_uniq("tmp"), MIR_VAR_TEMP);

   ihash_put(g->temps, type.bits, (void *)(uintptr_t)temp.bits);
   return temp;
}

static gen_stack_t vlog_push_block(gen_stack_t *gs, block_info_t *block)
{
   gen_stack_t this = {
      .block  = block,
      .cscope = gs->cscope,
      .up     = gs,
   };
   return this;
}

static gen_stack_t vlog_push_loop(gen_stack_t *gs, loop_info_t *loop)
{
   gen_stack_t this = {
      .loop   = loop,
      .cscope = gs->cscope,
      .up     = gs,
   };
   return this;
}

static mir_type_t vlog_slice_type(vlog_gen_t *g, mir_type_t type, unsigned size,
                                  bool issigned)
{
   // Part of a two-state vector is also two-state
   if (mir_get_class(g->mu, type) == MIR_TYPE_VEC2)
      return vlog_twostate_type(g, size, issigned);
   else
      return mir_vec4_type(g->mu, size, issigned);
}

static mir_type_t vlog_object_type(vlog_gen_t *g, const type_info_t *ti,
                                   unsigned nelems)
{
   // Type of a vector with the elements of an unpacked array, the first
   // one at the left

   if (nelems == 1 || !(mir_get_class(g->mu, ti->type) == MIR_TYPE_VEC2
                        || mir_get_class(g->mu, ti->type) == MIR_TYPE_VEC4))
      return ti->type;
   else if (ti->twostate)
      return vlog_twostate_type(g, ti->size * nelems, false);
   else
      return mir_vec4_type(g->mu, ti->size * nelems, false);
}

static mir_value_t vlog_loop_start(vlog_gen_t *g, vlog_loop_t *loop,
                                   unsigned first)
{
   // Start a loop over the elements of an array

   mir_type_t t_offset = mir_offset_type(g->mu);

   loop->var = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP, ident_uniq("i"),
                           MIR_VAR_TEMP);
   mir_build_store(g->mu, loop->var, mir_const(g->mu, t_offset, first));

   loop->body_bb = mir_add_block(g->mu);
   mir_build_jump(g->mu, loop->body_bb);

   mir_set_cursor(g->mu, loop->body_bb, MIR_APPEND);
   return mir_build_load(g->mu, loop->var);
}

static void vlog_loop_end(vlog_gen_t *g, vlog_loop_t *loop, unsigned limit)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t one = mir_const(g->mu, t_offset, 1);
   mir_value_t cur = mir_build_load(g->mu, loop->var);
   mir_value_t next = mir_build_add(g->mu, t_offset, cur, one);
   mir_build_store(g->mu, loop->var, next);

   mir_block_t exit_bb = mir_add_block(g->mu);

   mir_value_t more = mir_build_cmp(g->mu, MIR_CMP_LT, next,
                                    mir_const(g->mu, t_offset, limit));
   mir_build_cond(g->mu, more, loop->body_bb, exit_bb);

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
}

static mir_value_t vlog_add_bits(vlog_gen_t *g, unsigned size)
{
   // Temporary with one element for each bit of a vector
   mir_type_t t_array = mir_carray_type(g->mu, size, mir_logic_type(g->mu));
   return mir_add_var(g->mu, t_array, MIR_NULL_STAMP, ident_uniq("bits"),
                      MIR_VAR_TEMP);
}

static void vlog_unpack_at(vlog_gen_t *g, mir_value_t value, mir_value_t ptr)
{
   if (mir_get_size(g->mu, mir_get_type(g->mu, value)) > 1)
      mir_build_unpack(g->mu, value, 0, ptr);
   else
      mir_build_store(g->mu, ptr,
                      mir_build_unpack(g->mu, value, 0, MIR_NULL_VALUE));
}

static mir_value_t vlog_pack_at(vlog_gen_t *g, mir_type_t type,
                                mir_value_t ptr)
{
   if (mir_get_size(g->mu, type) == 1)
      ptr = mir_build_load(g->mu, ptr);

   return mir_build_pack(g->mu, type, ptr);
}

static mir_value_t vlog_scaled_index(vlog_gen_t *g, mir_value_t index,
                                     unsigned scale)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   return mir_build_mul(g->mu, t_offset, index,
                        mir_const(g->mu, t_offset, scale));
}

static mir_value_t vlog_load_object(vlog_gen_t *g, const vlog_select_t *select)
{
   // Load all the elements of an array in local storage as a vector

   if (select->nelems <= 1) {
      if (mir_is(g->mu, select->obj, MIR_TYPE_POINTER))
         return mir_build_load(g->mu, select->obj);
      else
         return select->obj;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   mir_value_t first = mir_build_array_ref(g->mu, select->obj, zero);
   mir_type_t t_elem = mir_get_elem(g->mu, mir_get_type(g->mu, first));

   const unsigned size = mir_get_size(g->mu, t_elem);
   const unsigned total = size * select->nelems;
   mir_value_t bits = vlog_add_bits(g, total);

   vlog_loop_t loop;
   mir_value_t i = vlog_loop_start(g, &loop, 0);
   mir_value_t elem =
      mir_build_load(g->mu, mir_build_array_ref(g->mu, select->obj, i));
   mir_value_t pos = vlog_scaled_index(g, i, size);
   vlog_unpack_at(g, elem, mir_build_array_ref(g->mu, bits, pos));
   vlog_loop_end(g, &loop, select->nelems);

   mir_type_t type = vlog_slice_type(g, t_elem, total, false);
   return mir_build_pack(g->mu, type,
                         mir_build_array_ref(g->mu, bits, zero));
}

static void vlog_store_object(vlog_gen_t *g, mir_value_t obj, unsigned nelems,
                              mir_value_t value)
{
   // Inverse of vlog_load_object

   if (nelems <= 1) {
      mir_build_store(g->mu, obj, value);
      return;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   mir_value_t first = mir_build_array_ref(g->mu, obj, zero);
   mir_type_t t_elem = mir_get_elem(g->mu, mir_get_type(g->mu, first));

   const unsigned size = mir_get_size(g->mu, t_elem);
   assert(mir_get_size(g->mu, mir_get_type(g->mu, value)) == size * nelems);

   mir_value_t bits = vlog_add_bits(g, size * nelems);
   mir_build_unpack(g->mu, value, 0,
                    mir_build_array_ref(g->mu, bits, zero));

   vlog_loop_t loop;
   mir_value_t i = vlog_loop_start(g, &loop, 0);
   mir_value_t pos = vlog_scaled_index(g, i, size);
   mir_value_t elem =
      vlog_pack_at(g, t_elem, mir_build_array_ref(g->mu, bits, pos));
   mir_build_store(g->mu, mir_build_array_ref(g->mu, obj, i), elem);
   vlog_loop_end(g, &loop, nelems);
}

static mir_value_t vlog_each_start(vlog_gen_t *g, vlog_each_t *each,
                                   mir_value_t count)
{
   // Start a loop over a number of elements which is only known at run time

   mir_type_t t_offset = mir_offset_type(g->mu);

   each->var = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP, ident_uniq("i"),
                           MIR_VAR_TEMP);
   mir_build_store(g->mu, each->var, mir_const(g->mu, t_offset, 0));

   each->test_bb = mir_add_block(g->mu);
   each->exit_bb = mir_add_block(g->mu);

   mir_block_t body_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, each->test_bb);

   mir_set_cursor(g->mu, each->test_bb, MIR_APPEND);
   mir_value_t i = mir_build_load(g->mu, each->var);
   mir_value_t more = mir_build_cmp(g->mu, MIR_CMP_LT, i, count);
   mir_build_cond(g->mu, more, body_bb, each->exit_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);
   return i;
}

static void vlog_each_end(vlog_gen_t *g, vlog_each_t *each)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t one = mir_const(g->mu, t_offset, 1);
   mir_value_t i = mir_build_load(g->mu, each->var);
   mir_build_store(g->mu, each->var, mir_build_add(g->mu, t_offset, i, one));
   mir_build_jump(g->mu, each->test_bb);

   mir_set_cursor(g->mu, each->exit_bb, MIR_APPEND);
}

static mir_value_t vlog_repeat_vector(vlog_gen_t *g, mir_type_t type,
                                      mir_value_t value, unsigned count)
{
   // Vector with COUNT copies of the value

   if (count == 1)
      return value;

   mir_type_t t_offset = mir_offset_type(g->mu);
   const unsigned size = mir_get_size(g->mu, mir_get_type(g->mu, value));
   mir_value_t bits = vlog_add_bits(g, size * count);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   mir_value_t first = mir_build_array_ref(g->mu, bits, zero);
   vlog_unpack_at(g, value, first);

   vlog_loop_t loop;
   mir_value_t i = vlog_loop_start(g, &loop, 1);
   mir_value_t pos = vlog_scaled_index(g, i, size);
   mir_build_copy(g->mu, mir_build_array_ref(g->mu, bits, pos),
                  mir_build_array_ref(g->mu, bits, zero),
                  mir_const(g->mu, t_offset, size));
   vlog_loop_end(g, &loop, count);

   return mir_build_pack(g->mu, type,
                         mir_build_array_ref(g->mu, bits, zero));
}

static void vlog_check_array_size(vlog_node_t left, vlog_node_t right)
{
   // Sizes which depend on a parameter are not known before elaboration

   if (!vlog_is_array(left) || !vlog_is_array(right))
      return;

   const unsigned lwidth = vlog_width(left) * vlog_total_elements(left);
   const unsigned rwidth = vlog_width(right);
   if (lwidth != rwidth)
      fatal_at(vlog_loc(right), "unpacked array with a total of %u bits is "
               "not compatible with an array with a total of %u bits", rwidth,
               lwidth);
}

static mir_value_t vlog_lower_x(vlog_gen_t *g, mir_type_t type)
{
   if (mir_get_class(g->mu, type) == MIR_TYPE_VEC2)
      return mir_const_vec(g->mu, type, 0, 0);
   else if (mir_get_size(g->mu, type) <= 64)
      return mir_const_vec(g->mu, type, ~UINT64_C(0), ~UINT64_C(0));
   else {
      // The X bit is extended to the full width
      mir_type_t t_logic = mir_vec4_type(g->mu, 1, true);
      mir_value_t x = mir_const_vec(g->mu, t_logic, 1, 1);
      return mir_build_cast(g->mu, type, x);
   }
}

static mir_value_t vlog_lower_zero(vlog_gen_t *g, mir_type_t type)
{
   if (mir_get_class(g->mu, type) == MIR_TYPE_REAL)
      return mir_const_real(g->mu, type, 0.0);
   else if (mir_get_size(g->mu, type) <= 64)
      return mir_const_vec(g->mu, type, 0, 0);
   else {
      mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
      mir_value_t zero = mir_const_vec(g->mu, t_logic, 0, 0);
      return mir_build_cast(g->mu, type, zero);
   }
}

static bool vlog_has_string_type(vlog_gen_t *g, mir_value_t value)
{
   return mir_is_string(g->mu, mir_get_type(g->mu, value));
}

static mir_value_t vlog_string_op(vlog_gen_t *g, int op,
                                  mir_type_t type, int nargs, ...)
{
   mir_value_t args[3];

   va_list ap;
   va_start(ap, nargs);

   for (int i = 0; i < ARRAY_LEN(args); i++)
      args[i] = i < nargs ? va_arg(ap, mir_value_t)
         : mir_const(g->mu, mir_offset_type(g->mu), 0);

   va_end(ap);

   mir_value_t result = mir_build_string_op(g->mu, mir_enum(op), type,
                                            args[0], args[1], args[2]);
   mir_build_consume(g->mu, result);
   return result;
}

static void vlog_string_append(vlog_gen_t *g, mir_value_t value)
{
   // Add the characters in a vector or another string to the end of the
   // string that is being built.  Other expressions must not be evaluated
   // until this is finished.

   mir_type_t t_offset = mir_offset_type(g->mu);

   if (vlog_has_string_type(g, value)) {
      vlog_string_op(g, VSTRING_ADD_STRING, t_offset, 2, value,
                     mir_const(g->mu, t_offset, 1));
      return;
   }

   value = vlog_cast_unsigned(g, value);

   const int size = mir_get_size(g->mu, mir_get_type(g->mu, value));
   const int nbytes = (size + 7) / 8;

   if (nbytes == 0)
      return;

   value = mir_build_cast(g->mu, mir_vec4_type(g->mu, nbytes * 8, false),
                          value);

   for (int pos = 0; pos < nbytes; ) {
      const int count = (nbytes - pos) % 8 ?: 8;
      mir_type_t t_part = mir_vec4_type(g->mu, count * 8, false);
      mir_type_t t_bits = mir_vec2_type(g->mu, count * 8, false);
      mir_value_t part =
         mir_build_extract(g->mu, t_part, value,
                           mir_const(g->mu, t_offset, pos * 8));
      vlog_string_op(g, VSTRING_ADD_BITS, t_offset, 2,
                     mir_build_cast(g->mu, t_bits, part),
                     mir_const(g->mu, t_offset, count));
      pos += count;
   }
}

static mir_value_t vlog_string_finish(vlog_gen_t *g)
{
   return vlog_string_op(g, VSTRING_FINISH, mir_vstring_type(g->mu), 0);
}

static mir_value_t vlog_string_to_vector(vlog_gen_t *g, mir_type_t type,
                                         mir_value_t value)
{
   // The last character is at the right, see 1800-2023 section 6.16

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_word = mir_vec2_type(g->mu, 64, false);

   const int size = mir_get_size(g->mu, type);
   if (size <= 64) {
      mir_value_t bits = vlog_string_op(g, VSTRING_GET_BITS, t_word, 2, value,
                                        mir_const(g->mu, t_offset, 0));
      return mir_build_cast(g->mu, type, bits);
   }

   mir_type_t t_full = mir_vec4_type(g->mu, size, false);
   mir_value_t result = vlog_lower_zero(g, t_full);

   for (int i = 0, right = size; right > 0; i++, right -= 64) {
      mir_value_t bits = vlog_string_op(g, VSTRING_GET_BITS, t_word, 2, value,
                                        mir_const(g->mu, t_offset, i));
      const int count = MIN(right, 64);
      mir_type_t t_part = mir_vec4_type(g->mu, count, false);
      result = mir_build_insert(g->mu, mir_build_cast(g->mu, t_part, bits),
                                result,
                                mir_const(g->mu, t_offset, right - count));
   }

   return mir_build_cast(g->mu, type, result);
}

static mir_value_t vlog_real_to_bits(vlog_gen_t *g, mir_type_t type,
                                     mir_value_t value)
{
   mir_type_t t_word = mir_vec2_type(g->mu, 64, false);
   mir_value_t bits = vlog_string_op(g, VSTRING_REAL_TO_BITS, t_word, 1, value);
   return mir_build_cast(g->mu, type, bits);
}

static mir_value_t vlog_bits_to_real(vlog_gen_t *g, mir_value_t bits)
{
   mir_type_t t_word = mir_vec2_type(g->mu, 64, false);
   return vlog_string_op(g, VSTRING_BITS_TO_REAL, mir_double_type(g->mu), 1,
                         mir_build_cast(g->mu, t_word, bits));
}

static mir_value_t vlog_wide_to_real(vlog_gen_t *g, mir_value_t value)
{
   // An integer which does not fit in 64 bits with a sign

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_word = mir_vec2_type(g->mu, 64, false);
   mir_type_t t_real = mir_double_type(g->mu);

   mir_type_t type = mir_get_type(g->mu, value);
   const int size = mir_get_size(g->mu, type);
   const int nwords = (size + 63) / 64;

   if (mir_get_class(g->mu, type) == MIR_TYPE_VEC4)
      value = vlog_lower_known_bits(g, value);

   mir_type_t t_full = mir_vec4_type(g->mu, nwords * 64, false);

   mir_value_t negative = MIR_NULL_VALUE;
   if (mir_get_signed(g->mu, type)) {
      mir_type_t t_signed = mir_vec4_type(g->mu, nwords * 64, true);
      value = mir_build_cast(g->mu, t_signed, value);

      mir_type_t t_bit = mir_vec4_type(g->mu, 1, false);
      mir_value_t sign =
         mir_build_extract(g->mu, t_bit, mir_build_cast(g->mu, t_full, value),
                           mir_const(g->mu, t_offset, 0));
      negative = vlog_lower_test(g, sign);

      mir_value_t neg = mir_build_unary(g->mu, MIR_VEC_SUB, t_signed, value);
      value = mir_build_select(g->mu, t_signed, negative, neg, value);
   }

   value = mir_build_cast(g->mu, t_full, value);

   for (int i = 0; i < nwords; i++) {
      mir_type_t t_part = mir_vec4_type(g->mu, 64, false);
      mir_value_t part =
         mir_build_extract(g->mu, t_part, value,
                           mir_const(g->mu, t_offset, i * 64));
      vlog_string_op(g, VSTRING_ADD_WORD, t_offset, 2,
                     mir_build_cast(g->mu, t_word, part),
                     mir_const(g->mu, t_offset, i == 0));
   }

   mir_value_t real = vlog_string_op(g, VSTRING_WORDS_TO_REAL, t_real, 0);
   if (mir_is_null(negative))
      return real;

   return mir_build_select(g->mu, t_real, negative,
                           mir_build_neg(g->mu, t_real, real), real);
}

static mir_value_t vlog_real_to_wide(vlog_gen_t *g, mir_type_t type,
                                     mir_value_t value)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_word = mir_vec2_type(g->mu, 64, false);

   const int size = mir_get_size(g->mu, type);
   if (size <= 64) {
      mir_value_t bits = vlog_string_op(g, VSTRING_REAL_TO_WORD, t_word, 2,
                                        value, mir_const(g->mu, t_offset, 0));
      return mir_build_cast(g->mu, type, bits);
   }

   mir_type_t t_full = mir_vec4_type(g->mu, size, false);
   mir_value_t result = vlog_lower_zero(g, t_full);

   for (int i = 0, right = size; right > 0; i++, right -= 64) {
      mir_value_t bits = vlog_string_op(g, VSTRING_REAL_TO_WORD, t_word, 2,
                                        value, mir_const(g->mu, t_offset, i));
      const int count = MIN(right, 64);
      mir_type_t t_part = mir_vec4_type(g->mu, count, false);
      result = mir_build_insert(g->mu, mir_build_cast(g->mu, t_part, bits),
                                result,
                                mir_const(g->mu, t_offset, right - count));
   }

   return mir_build_cast(g->mu, type, result);
}

static mir_value_t vlog_real_to_vector(vlog_gen_t *g, mir_type_t type,
                                       mir_value_t value)
{
   // Convert to no more than 64 bits: the low bits of a value that is out
   // of the range of the machine instruction are found by the library

   mir_type_t t_int64 = mir_int_type(g->mu, INT64_MIN, INT64_MAX);
   const double limit = 0x1p63;

   double cval;
   if (mir_get_const_real(g->mu, value, &cval)) {
      if (cval >= -limit && cval < limit)
         return mir_build_cast(g->mu, type,
                               mir_build_cast(g->mu, t_int64, value));
      else
         return vlog_real_to_wide(g, type, value);
   }

   mir_type_t t_real = mir_get_type(g->mu, value);
   mir_value_t above =
      mir_build_cmp(g->mu, MIR_CMP_GEQ, value,
                    mir_const_real(g->mu, t_real, -limit));
   mir_value_t below =
      mir_build_cmp(g->mu, MIR_CMP_LT, value,
                    mir_const_real(g->mu, t_real, limit));

   mir_block_t fast_bb = mir_add_block(g->mu);
   mir_block_t slow_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);

   mir_value_t var = mir_add_var(g->mu, t_int64, MIR_NULL_STAMP,
                                 ident_uniq("round"), MIR_VAR_TEMP);

   mir_build_cond(g->mu, mir_build_and(g->mu, above, below),
                  fast_bb, slow_bb);

   mir_set_cursor(g->mu, fast_bb, MIR_APPEND);
   mir_build_store(g->mu, var, mir_build_cast(g->mu, t_int64, value));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, slow_bb, MIR_APPEND);
   mir_type_t t_word = mir_vec2_type(g->mu, 64, true);
   mir_value_t slow = vlog_real_to_wide(g, t_word, value);
   mir_build_store(g->mu, var, mir_build_cast(g->mu, t_int64, slow));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
   return mir_build_cast(g->mu, type, mir_build_load(g->mu, var));
}

static mir_value_t vlog_lower_cast(vlog_gen_t *g, mir_type_t type,
                                   mir_value_t value)
{
   const bool to_string = mir_is_string(g->mu, type);
   if (vlog_has_string_type(g, value)) {
      if (to_string)
         return value;

      switch (mir_get_class(g->mu, type)) {
      case MIR_TYPE_VEC2:
      case MIR_TYPE_VEC4:
         return vlog_string_to_vector(g, type, value);
      default:
         value = vlog_string_to_vector(g, mir_vec2_type(g->mu, 64, false),
                                       value);
         break;
      }
   }
   else if (to_string) {
      vlog_string_append(g, value);
      return vlog_string_finish(g);
   }

   mir_type_t value_type = mir_get_type(g->mu, value);
   const mir_class_t from = mir_get_class(g->mu, value_type);
   const mir_class_t to = mir_get_class(g->mu, type);

   if (vlog_is_shortreal(g, type)) {
      if (mir_equals(value_type, type))
         return value;

      mir_type_t t_real = mir_real_type(g->mu, -DBL_MAX, DBL_MAX);
      return vlog_string_op(g, VSTRING_SHORTREAL, type, 1,
                            vlog_lower_cast(g, t_real, value));
   }

   const bool from_vec = from == MIR_TYPE_VEC4 || from == MIR_TYPE_VEC2;
   const bool to_vec = to == MIR_TYPE_VEC4 || to == MIR_TYPE_VEC2;

   if ((to == MIR_TYPE_REAL && from_vec) || (from == MIR_TYPE_REAL && to_vec)) {
      mir_type_t t_vec = from_vec ? value_type : type;
      const int size = mir_get_size(g->mu, t_vec);
      if (size > 64 || (size == 64 && !mir_get_signed(g->mu, t_vec)))
         return from_vec ? vlog_wide_to_real(g, value)
            : vlog_real_to_wide(g, type, value);

      if (to_vec)
         return vlog_real_to_vector(g, type, value);

      mir_type_t t_int64 = mir_int_type(g->mu, INT64_MIN, INT64_MAX);
      mir_value_t intg = vlog_lower_cast(g, t_int64, value);
      return mir_build_cast(g->mu, type, intg);
   }
   else if (from_vec && (to == MIR_TYPE_INT || to == MIR_TYPE_OFFSET)) {
      const int size = mir_get_size(g->mu, value_type);
      const bool issigned = mir_get_signed(g->mu, value_type);
      if (size > 64) {
         // Only the low bits are used
         value_type = from == MIR_TYPE_VEC4
            ? mir_vec4_type(g->mu, 64, issigned)
            : mir_vec2_type(g->mu, 64, issigned);
         value = mir_build_cast(g->mu, value_type, value);
      }

      // TODO: how to handle X here
      if (from == MIR_TYPE_VEC4) {
         mir_type_t t_vec2 =
            mir_vec2_type(g->mu, MIN(size, 64), issigned);
         value = mir_build_cast(g->mu, t_vec2, value);
      }

      return mir_build_cast(g->mu, type, value);
   }
   else
      return mir_build_cast(g->mu, type, value);
}

static mir_value_t vlog_lower_test(vlog_gen_t *g, mir_value_t value)
{
   if (mir_is_vector(g->mu, value))
      return mir_build_test(g->mu, value);

   mir_type_t type = mir_get_type(g->mu, value);
   if (mir_equals(type, mir_bool_type(g->mu)))
      return value;
   else {
      mir_value_t zero = vlog_lower_zero(g, type);
      mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_EQ, value, zero);
      return mir_build_not(g->mu, cmp);
   }
}

static mir_value_t vlog_lower_offset(vlog_gen_t *g, mir_value_t index)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t cast = vlog_lower_cast(g, t_offset, index);

   mir_type_t t_index = mir_get_type(g->mu, index);
   if (!mir_is_vector(g->mu, index) || mir_get_size(g->mu, t_index) <= 32)
      return cast;

   // A large value must stay outside the bounds when only the low bits
   // are used or the offset is multiplied by the size of an element
   const int size = mir_get_size(g->mu, t_index);
   const bool issigned = mir_get_signed(g->mu, t_index);
   mir_type_t t_small = mir_vec2_type(g->mu, issigned ? 32 : 31, issigned);
   mir_type_t t_known = vlog_twostate_type(g, size, issigned);
   mir_value_t known = mir_build_cast(g->mu, t_known, index);
   mir_value_t small = mir_build_cast(g->mu, t_small, index);
   mir_value_t same =
      mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_known, known,
                       mir_build_cast(g->mu, t_known, small));

   return mir_build_select(g->mu, t_offset, mir_build_test(g->mu, same), cast,
                           mir_const(g->mu, t_offset, INT32_MAX));
}

static mir_value_t vlog_lower_array_off(vlog_gen_t *g, vlog_node_t r,
                                        unsigned size, mir_value_t index)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t cast = vlog_lower_offset(g, index);

   if (r == NULL)   // Packed structure
      return mir_build_sub(g->mu, t_offset,
                           mir_const(g->mu, t_offset, size - 1), cast);

   assert(vlog_kind(r) == V_DIMENSION);

   if (vlog_is_dynamic_dim(r))
      return cast;  // Dynamic arrays are always zero based
   else {
      int64_t lconst, rconst;
      vlog_bounds(r, &lconst, &rconst);

      mir_value_t left = mir_const(g->mu, t_offset, lconst);

      if (lconst < rconst)
         return mir_build_sub(g->mu, t_offset, cast, left);
      else
         return mir_build_sub(g->mu, t_offset, left, cast);
   }
}

static mir_value_t vlog_lower_offset_min(vlog_gen_t *g, mir_value_t left,
                                         mir_value_t right)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_LT, left, right);
   return mir_build_select(g->mu, t_offset, cmp, left, right);
}

static mir_value_t vlog_lower_offset_max(vlog_gen_t *g, mir_value_t left,
                                         mir_value_t right)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_GT, left, right);
   return mir_build_select(g->mu, t_offset, cmp, left, right);
}

static mir_value_t vlog_lower_array_param(vlog_gen_t *g, vlog_node_t v,
                                          const type_info_t *ti)
{
   // Pointer to a constant table with the elements of an unpacked array
   // local parameter in the same format as the value of a signal

   vlog_node_t elems = vlog_value(v);
   const int nelems = vlog_kind(elems) == V_CONCAT ? vlog_params(elems) : 0;

   mir_type_t t_logic = mir_logic_type(g->mu);
   const size_t count = (size_t)nelems * ti->size;

   const bool is_real = !mir_is_null(ti->real);
   if (nelems == vlog_size(v)
       && (is_real || mir_is_string(g->mu, ti->type))) {
      // The numbers of the strings are not known until run time
      mir_type_t t_offset = mir_offset_type(g->mu);
      mir_type_t t_array = mir_carray_type(g->mu, count, t_logic);
      mir_value_t base = mir_add_var(g->mu, t_array, MIR_NULL_STAMP,
                                     ident_uniq("elems"), MIR_VAR_TEMP);

      for (int i = 0; i < nelems; i++) {
         vlog_node_t e = vlog_param(elems, i);
         mir_value_t value = is_real
            ? vlog_lower_as_object(g, e, ti) : vlog_lower_string(g, e);
         mir_value_t pos = mir_const(g->mu, t_offset, i * ti->size);
         mir_build_unpack(g->mu, value, 0,
                          mir_build_array_ref(g->mu, base, pos));
      }

      return base;
   }

   bool valid = nelems > 0 && nelems == vlog_size(v);
   for (int i = 0; valid && i < nelems; i++) {
      vlog_node_t e = vlog_param(elems, i);
      valid = vlog_kind(e) == V_NUMBER
         && number_width(vlog_number(e)) == ti->size;
   }

   if (!valid)
      fatal_at(vlog_loc(v), "sorry, array parameter %pQ can only be indexed "
               "with a constant expression", vlog_ident(v));

   mir_value_t *values LOCAL = xmalloc_array(count, sizeof(mir_value_t));

   mir_value_t bits[4];
   for (int i = 0; i < ARRAY_LEN(bits); i++)
      bits[i] = mir_const(g->mu, t_logic, i);

   for (int i = 0, pos = 0; i < nelems; i++) {
      number_t n = vlog_number(vlog_param(elems, i));
      for (int j = ti->size - 1; j >= 0; j--)
         values[pos++] = bits[number_bit(n, j)];
   }

   mir_type_t t_table = mir_carray_type(g->mu, count, t_logic);
   mir_value_t table = mir_const_array(g->mu, t_table, values, count);
   return mir_build_address_of(g->mu, table);
}

static bool vlog_is_table(vlog_gen_t *g, mir_value_t obj)
{
   // True for the result of vlog_lower_array_param
   return mir_points_to(g->mu, obj, MIR_TYPE_INT);
}

static bool vlog_is_class_member(vlog_node_t v)
{
   if (vlog_kind(v) != V_MEMBER_REF)
      return false;

   vlog_node_t type = vlog_get_type(vlog_value(v));
   return type != NULL && vlog_kind(type) == V_CLASS_DECL;
}

static mir_type_t vlog_handle_type(vlog_gen_t *g)
{
   return mir_vec2_type(g->mu, 64, false);
}

static mir_value_t vlog_empty_array(vlog_gen_t *g)
{
   return mir_const_vec(g->mu, vlog_handle_type(g), 0, 0);
}

static void vlog_get_array_info(vlog_gen_t *g, vlog_shape_t elem,
                                array_info_t *info)
{
   // Find how the elements of a dynamic array with the given type are
   // stored.  Dimensions of fixed size before the next dynamic one are
   // part of the element.

   info->elem   = elem;
   info->leaf   = NULL;
   info->nelems = 1;
   info->part   = false;
   info->dim    = NULL;
   info->assoc  = MIR_NULL_VALUE;
   info->keys   = MIR_NULL_VALUE;

   const int ndims = vlog_shape_unpacked(elem);
   for (int i = 0; i < ndims; i++) {
      vlog_node_t dim = vlog_shape_dim(elem, i);
      if (vlog_is_dynamic_dim(dim)) {
         info->ti     = vlog_handle_info(g);
         info->layout = ARRAY_LAYOUT(info->nelems, ARRAY_HANDLES);
         return;
      }

      info->nelems *= vlog_size(dim);
   }

   vlog_node_t leaf = vlog_shape_leaf(elem);

   while (vlog_kind(leaf) == V_TYPE_DECL
          || (vlog_kind(leaf) == V_DATA_TYPE && vlog_has_type(leaf)
              && vlog_ranges(leaf) == vlog_unpacked_dims(leaf)))
      leaf = vlog_type(leaf);

   info->leaf = leaf;
   info->ti   = info->nelems > 1
      ? vlog_element_info(g, leaf) : vlog_type_info(g, leaf);

   if (vlog_kind(leaf) == V_DATA_TYPE && vlog_is_array(leaf)
       && vlog_is_real(leaf)) {
      const type_info_t *bits =
         vlog_real_bits_info(g, vlog_is_short_type(leaf));

      if (info->nelems == 1) {
         type_info_t *ti = mir_malloc(g->mu, sizeof(type_info_t));
         *ti = *bits;
         ti->type = bits->real;
         ti->real = MIR_NULL_TYPE;

         info->ti = ti;
      }
      else
         info->ti = bits;

      info->part = true;
   }
   else if (vlog_kind(leaf) == V_DATA_TYPE && vlog_is_array(leaf)) {
      // The type of the elements does not have a node in the syntax tree
      unsigned count = 1;
      const int nunpacked = vlog_unpacked_dims(leaf);
      for (int i = 0; i < nunpacked; i++)
         count *= vlog_size(vlog_range(leaf, i));

      vlog_node_t last = vlog_range(leaf, nunpacked - 1);
      const bool is_signed = vlog_flags(last) & VLOG_F_SIGNED;

      type_info_t *ti = mir_malloc(g->mu, sizeof(type_info_t));
      *ti = *info->ti;

      ti->size /= count;

      if (vlog_subkind(leaf) == DT_STRING)
         ti->type = mir_vstring_type(g->mu);
      else
         ti->type = vlog_slice_type(g, ti->type, ti->size, is_signed);

      info->ti   = ti;
      info->part = true;
   }

   int flags = 0;
   if (mir_get_class(g->mu, info->ti->type) == MIR_TYPE_VEC4)
      flags |= ARRAY_FOUR_STATE;

   if (vlog_has_handles(leaf))
      flags |= info->ti->size == 64 ? ARRAY_HANDLES : ARRAY_EMBEDDED;

   info->layout = ARRAY_LAYOUT(info->nelems, flags);
}

static void vlog_find_handles(vlog_node_t type, unsigned offset,
                              pos_list_t *list)
{
   // Positions of the dynamic arrays inside a value from the left

   if (vlog_has_dynamic_dims(type)) {
      const unsigned size = vlog_size(type);
      for (unsigned i = 0; i < size; i += 64)
         APUSH(*list, offset + i);

      return;
   }

   switch (vlog_kind(type)) {
   case V_TYPE_DECL:
      vlog_find_handles(vlog_type(type), offset, list);
      break;
   case V_DATA_TYPE:
      if (vlog_has_type(type) && vlog_has_handles(type)) {
         const unsigned size = vlog_size(type);
         const unsigned stride = vlog_size(vlog_type(type));
         for (unsigned i = 0; i < size; i += stride)
            vlog_find_handles(vlog_type(type), offset + i, list);
      }
      break;
   case V_STRUCT_DECL:
      {
         const int ndecls = vlog_decls(type);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(type, i);
            if (vlog_has_handles(d))
               vlog_find_handles(vlog_type(d),
                                 offset + vlog_member_offset(type, d), list);
         }
      }
      break;
   default:
      break;
   }
}

static mir_value_t vlog_handle_table(vlog_gen_t *g, vlog_shape_t shape,
                                     unsigned size)
{
   // Numbers of the words in a vector which are the address of an array

   pos_list_t list = AINIT;

   array_info_t info;
   vlog_get_array_info(g, shape, &info);

   for (unsigned i = 0; i < info.nelems; i++) {
      if (info.leaf == NULL)
         APUSH(list, i * 64);
      else
         vlog_find_handles(info.leaf, i * info.ti->size, &list);
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_table = mir_carray_type(g->mu, list.count + 2, t_offset);

   mir_value_t *words LOCAL =
      xmalloc_array(list.count + 2, sizeof(mir_value_t));
   words[0] = mir_const(g->mu, t_offset, size / 64);
   words[1] = mir_const(g->mu, t_offset, list.count);
   for (int i = 0; i < list.count; i++)
      words[i + 2] =
         mir_const(g->mu, t_offset, (size - list.items[i] - 64) / 64);

   mir_value_t table =
      mir_const_array(g->mu, t_table, words, list.count + 2);

   ACLEAR(list);
   return mir_build_address_of(g->mu, table);
}

static void vlog_use_real_bits(vlog_gen_t *g, array_info_t *info)
{
   // The elements of a dynamic array of real numbers have the same size in
   // memory as those of an array of fixed size but not the same type

   if (mir_get_class(g->mu, info->ti->type) == MIR_TYPE_REAL)
      info->ti =
         vlog_real_bits_info(g, vlog_is_shortreal(g, info->ti->type));
}

static unsigned vlog_scalar_size(vlog_gen_t *g, const array_info_t *info)
{
   // Number of bits in each scalar of an element

   if (mir_get_class(g->mu, info->ti->type) == MIR_TYPE_REAL)
      return 64;
   else
      return info->ti->size;
}

static mir_value_t vlog_element_table(vlog_gen_t *g, const array_info_t *info)
{
   if (info->layout & ARRAY_EMBEDDED) {
      const vlog_shape_t leaf = { .decl = info->leaf };
      return vlog_handle_table(g, leaf, info->ti->size);
   }
   else
      return mir_const(g->mu, mir_offset_type(g->mu), 0);
}

static mir_value_t vlog_new_array(vlog_gen_t *g, const array_info_t *info,
                                  mir_value_t count)
{
   // All the bits of the elements are zero

   mir_type_t t_offset = mir_offset_type(g->mu);

   return vlog_string_op(g, ARRAY_NEW, vlog_handle_type(g), 3, count,
                         mir_const(g->mu, t_offset, info->layout),
                         vlog_element_table(g, info));
}

static mir_value_t vlog_ensure_array(vlog_gen_t *g, const array_info_t *info,
                                     mir_value_t handle)
{
   // Make an object for an empty queue before inserting elements

   mir_value_t var = mir_add_var(g->mu, vlog_handle_type(g), MIR_NULL_STAMP,
                                 ident_uniq("array"), MIR_VAR_TEMP);
   mir_build_store(g->mu, var, handle);

   mir_block_t new_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, mir_build_test(g->mu, handle), merge_bb, new_bb);

   mir_set_cursor(g->mu, new_bb, MIR_APPEND);
   mir_value_t zero = mir_const(g->mu, mir_offset_type(g->mu), 0);
   mir_build_store(g->mu, var, vlog_new_array(g, info, zero));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
   return mir_build_load(g->mu, var);
}

static bool vlog_is_zero_default(vlog_gen_t *g, const array_info_t *info)
{
   // True if new elements do not need to be initialised

   if (info->leaf == NULL
       || mir_get_class(g->mu, info->ti->type) == MIR_TYPE_REAL)
      return true;
   else
      return mir_get_class(g->mu, info->ti->type) == MIR_TYPE_VEC2
         && !vlog_has_mixed_members(g, info->leaf);
}

static mir_value_t vlog_add_element(vlog_gen_t *g, const array_info_t *info)
{
   // Temporary for one element, returns a pointer to the first scalar

   mir_type_t type = info->ti->type;
   if (info->nelems > 1)
      type = mir_carray_type(g->mu, info->nelems, type);

   return mir_add_var(g->mu, type, MIR_NULL_STAMP, ident_uniq("elem"),
                      MIR_VAR_TEMP);
}

static mir_value_t vlog_lower_default_element(vlog_gen_t *g,
                                              const array_info_t *info)
{
   // Pointer to a new element with the default value

   mir_value_t ptr = vlog_add_element(g, info);

   mir_value_t def;
   if (info->leaf == NULL)
      def = vlog_empty_array(g);
   else if (info->part || !mir_is_null(info->ti->real))
      def = vlog_lower_default_value(g, info->ti);
   else
      def = vlog_lower_type_default(g, info->leaf);

   mir_build_store(g->mu, ptr, def);

   if (info->nelems > 1) {
      mir_type_t t_offset = mir_offset_type(g->mu);

      vlog_loop_t loop;
      mir_value_t i = vlog_loop_start(g, &loop, 1);
      mir_build_store(g->mu, mir_build_array_ref(g->mu, ptr, i), def);
      vlog_loop_end(g, &loop, info->nelems);

      return mir_build_array_ref(g->mu, ptr, mir_const(g->mu, t_offset, 0));
   }

   return ptr;
}

static void vlog_open_array(vlog_gen_t *g, const array_info_t *info,
                            mir_value_t handle, open_array_t *array)
{
   // Read the fields of the object which are used to access the elements.
   // The address of an empty array may be zero.

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_fields = mir_carray_type(g->mu, 3, t_offset);
   mir_type_t t_object = mir_pointer_type(g->mu, t_offset);

   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   const mir_value_t fields[3] = { zero, zero, zero };
   mir_value_t empty =
      mir_build_address_of(g->mu, mir_const_array(g->mu, t_fields, fields, 3));

   mir_value_t object =
      mir_build_select(g->mu, t_object, mir_build_test(g->mu, handle),
                       mir_build_cast(g->mu, t_object, handle), empty);

   array->count =
      mir_build_load(g->mu, mir_build_array_ref(g->mu, object,
                                                mir_const(g->mu, t_offset, 1)));

   if (info == NULL)
      return;   // Only the size is needed

   array->limit =
      mir_build_load(g->mu, mir_build_array_ref(g->mu, object,
                                                mir_const(g->mu, t_offset, 2)));
   array->data = mir_build_cast(g->mu, mir_pointer_type(g->mu, info->ti->type),
                                mir_build_load(g->mu, object));
}

static bool vlog_is_watched(vlog_node_t decl)
{
   // True if there is an event which is triggered by each change of the
   // dynamic array

   return vlog_kind(decl) == V_VAR_DECL
      && (vlog_flags(decl) & VLOG_F_WATCHED);
}

static mir_value_t vlog_array_count(vlog_gen_t *g, mir_value_t handle)
{
   open_array_t array;
   vlog_open_array(g, NULL, handle, &array);
   return array.count;
}

static mir_value_t vlog_array_element(vlog_gen_t *g, const array_info_t *info,
                                      const open_array_t *array,
                                      mir_value_t nth)
{
   return mir_build_array_ref(g->mu, array->data,
                              vlog_scaled_index(g, nth, info->nelems));
}

static mir_value_t vlog_select_valid(vlog_gen_t *g, const vlog_select_t *select)
{
   // Returns null if the select is never outside the bounds

   int64_t count;
   if (mir_get_const(g->mu, select->count, &count) && count > 0)
      return MIR_NULL_VALUE;

   mir_type_t t_offset = mir_offset_type(g->mu);
   return mir_build_cmp(g->mu, MIR_CMP_NEQ, select->count,
                        mir_const(g->mu, t_offset, 0));
}

static mir_value_t vlog_handle_offset(vlog_gen_t *g,
                                      const vlog_select_t *select)
{
   mir_value_t valid = vlog_select_valid(g, select);
   if (mir_is_null(valid))
      return select->dst_offset;

   mir_type_t t_offset = mir_offset_type(g->mu);
   return mir_build_select(g->mu, t_offset, valid, select->dst_offset,
                           mir_const(g->mu, t_offset, 0));
}

static mir_value_t vlog_load_handle(vlog_gen_t *g, const vlog_select_t *select)
{
   // Load the address of a dynamic array

   assert(select->nelems <= 1);

   mir_value_t value = select->obj;
   if (mir_is(g->mu, value, MIR_TYPE_POINTER))
      value = mir_build_load(g->mu, value);

   mir_type_t t_handle = vlog_handle_type(g);
   mir_type_t type = mir_get_type(g->mu, value);
   if (mir_get_size(g->mu, type) > 64) {
      mir_type_t t_part = vlog_slice_type(g, type, 64, false);
      value = mir_build_extract(g->mu, t_part, value,
                                vlog_handle_offset(g, select));
   }

   return mir_build_cast(g->mu, t_handle, value);
}

static mir_value_t vlog_valid_handle(vlog_gen_t *g, const vlog_select_t *select,
                                     mir_value_t handle)
{
   // An element outside the bounds of an array is an empty array

   mir_value_t valid = vlog_select_valid(g, select);
   if (mir_is_null(valid))
      return handle;

   return mir_build_select(g->mu, vlog_handle_type(g), valid, handle,
                           vlog_empty_array(g));
}

static void vlog_store_handle(vlog_gen_t *g, const vlog_select_t *select,
                              mir_value_t old, mir_value_t handle)
{
   // Change the address in the variable.  OLD is the value which was read
   // from it: this is written again if the select is outside the bounds.

   assert(mir_is(g->mu, select->obj, MIR_TYPE_POINTER));

   mir_value_t valid = vlog_select_valid(g, select);
   if (!mir_is_null(valid))
      handle = mir_build_select(g->mu, vlog_handle_type(g), valid,
                                handle, old);

   mir_type_t type = mir_get_elem(g->mu, mir_get_type(g->mu, select->obj));
   if (mir_get_size(g->mu, type) > 64) {
      mir_value_t cur = mir_build_load(g->mu, select->obj);
      mir_type_t t_part = vlog_slice_type(g, type, 64, false);
      mir_value_t part = mir_build_cast(g->mu, t_part, handle);
      handle = mir_build_insert(g->mu, part, cur,
                                vlog_handle_offset(g, select));
   }

   mir_build_store(g->mu, select->obj,
                   mir_build_cast(g->mu, type, handle));
}

static mir_value_t vlog_replace_array(vlog_gen_t *g, mir_value_t old,
                                      mir_value_t new)
{
   // Returns the value to store in a variable instead of the old one.  The
   // object is not replaced if processes wait for a change of it.

   return vlog_string_op(g, ARRAY_ASSIGN, vlog_handle_type(g), 2, old, new);
}

static mir_value_t vlog_array_in_range(vlog_gen_t *g, mir_value_t index,
                                       mir_value_t count)
{
   mir_value_t zero = mir_const(g->mu, mir_offset_type(g->mu), 0);
   mir_value_t low = mir_build_cmp(g->mu, MIR_CMP_GEQ, index, zero);
   mir_value_t high = mir_build_cmp(g->mu, MIR_CMP_LT, index, count);
   return mir_build_and(g->mu, low, high);
}

static mir_value_t vlog_array_index(vlog_gen_t *g, mir_value_t index)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t unknown = mir_const(g->mu, t_offset, ARRAY_UNKNOWN);

   mir_value_t defined = mir_build_defined(g->mu, index);

   int64_t known;
   if (mir_get_const(g->mu, defined, &known) && !known)
      return unknown;

   return mir_build_select(g->mu, t_offset, defined,
                           vlog_lower_offset(g, index), unknown);
}

static mir_value_t vlog_lower_key(vlog_gen_t *g, vlog_node_t dim,
                                  mir_value_t index, int extra,
                                  mir_value_t *flags)
{
   // Convert an index to the argument of an operation on an associative
   // array.  This is the number of a string, a word with the value, or a
   // pointer to a temporary for a wider vector.

   mir_type_t t_offset = mir_offset_type(g->mu);
   vlog_node_t type = vlog_has_type(dim) ? vlog_type(dim) : NULL;

   if (type != NULL && vlog_is_string(type)) {
      const int64_t key = ASSOC_KEY(ARRAY_KEY_STRING, 32);
      *flags = mir_const(g->mu, t_offset, key | extra);
      return vlog_lower_cast(g, mir_vstring_type(g->mu), index);
   }

   int kind = ARRAY_KEY_WILDCARD;
   unsigned size;
   bool is_signed = false;
   if (type != NULL) {
      const type_info_t *ti = vlog_type_info(g, type);
      size = ti->size;
      is_signed = mir_get_signed(g->mu, ti->type);
      kind = is_signed ? ARRAY_KEY_SIGNED : ARRAY_KEY_UNSIGNED;
   }
   else {
      // Always treated as unsigned with the size of the expression
      index = vlog_cast_unsigned(g, index);
      size = mir_get_size(g->mu, mir_get_type(g->mu, index));
   }

   int64_t key = ASSOC_KEY(kind, size) | extra;

   if (size > 64) {
      mir_type_t t_vec4 = mir_vec4_type(g->mu, size, is_signed);
      mir_value_t var = mir_add_var(g->mu, t_vec4, MIR_NULL_STAMP,
                                    ident_uniq("key"), MIR_VAR_TEMP);
      mir_build_store(g->mu, var, vlog_lower_cast(g, t_vec4, index));

      *flags = mir_const(g->mu, t_offset, key | ASSOC_POINTER);
      return var;
   }

   *flags = mir_const(g->mu, t_offset, key);

   if (mir_is(g->mu, index, MIR_TYPE_VEC4)) {
      mir_type_t t_vec4 = mir_vec4_type(g->mu, size, is_signed);
      index = vlog_lower_cast(g, t_vec4, index);

      mir_value_t defined = mir_build_defined(g->mu, index);
      *flags = mir_build_select(g->mu, t_offset, defined, *flags,
                                mir_const(g->mu, t_offset,
                                          key | ASSOC_UNKNOWN));
   }

   mir_type_t t_vec2 = mir_vec2_type(g->mu, size, is_signed);
   mir_type_t t_word = mir_vec2_type(g->mu, 64, is_signed);
   return mir_build_cast(g->mu, t_word, vlog_lower_cast(g, t_vec2, index));
}

static mir_value_t vlog_lower_index(vlog_gen_t *g, vlog_node_t dim,
                                    vlog_node_t v)
{
   // The index of an associative array is evaluated as if it was assigned
   // to a variable of the index type

   if (dim != NULL && vlog_is_assoc_dim(dim) && vlog_has_type(dim)
       && !vlog_is_string(vlog_type(dim))) {
      const type_info_t *ti = vlog_type_info(g, vlog_type(dim));
      if (vlog_is_fill(v))
         return vlog_lower_with_context(g, v, ti->type);
      else if (mir_is_null(ti->real) && !mir_is_null(ti->signal)
               && !vlog_has_objects(vlog_type(dim)))
         return vlog_lower_with_context(g, v,
                                        vlog_assign_context(g, ti->type, v));
   }

   return vlog_lower_rvalue(g, v);
}

static mir_value_t vlog_step_key(vlog_gen_t *g, vlog_node_t dim,
                                 mir_value_t handle, assoc_dir_t dir,
                                 mir_value_t index, mir_value_t *key)
{
   // Find another key of an associative array.  Returns true if there is one
   // and then KEY is its value.

   mir_type_t t_offset = mir_offset_type(g->mu);
   vlog_node_t type = vlog_type(dim);
   const type_info_t *ti = vlog_type_info(g, type);
   const bool is_string = vlog_is_string(type);
   const int extra = dir << ASSOC_DIR_SHIFT;

   mir_value_t flags, tmp;
   if (!mir_is_null(index))
      tmp = vlog_lower_key(g, dim, index, extra, &flags);

   if (mir_is_null(index) || !mir_is(g->mu, tmp, MIR_TYPE_POINTER)) {
      mir_type_t t_tmp;
      if (is_string)
         t_tmp = mir_vstring_type(g->mu);
      else if (ti->size <= 64)
         t_tmp = mir_vec2_type(g->mu, 64, false);
      else
         t_tmp = mir_vec4_type(g->mu, ti->size, false);

      mir_value_t var = mir_add_var(g->mu, t_tmp, MIR_NULL_STAMP,
                                    ident_uniq("key"), MIR_VAR_TEMP);

      if (mir_is_null(index)) {
         flags = mir_const(g->mu, t_offset, extra);
         mir_build_store(g->mu, var, vlog_lower_zero(g, t_tmp));
      }
      else
         mir_build_store(g->mu, var, mir_build_cast(g->mu, t_tmp, tmp));

      tmp = var;
   }

   mir_value_t found =
      vlog_string_op(g, ASSOC_STEP, t_offset, 3, handle, tmp, flags);

   *key = mir_build_load(g->mu, tmp);
   if (!is_string)
      *key = mir_build_cast(g->mu, ti->type, *key);

   return mir_build_cmp(g->mu, MIR_CMP_NEQ, found,
                        mir_const(g->mu, t_offset, 0));
}

static mir_value_t vlog_ensure_assoc(vlog_gen_t *g, const array_info_t *info,
                                     vlog_node_t dim, mir_value_t handle)
{
   // Like vlog_ensure_array for an associative array

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);

   mir_value_t var = mir_add_var(g->mu, t_handle, MIR_NULL_STAMP,
                                 ident_uniq("array"), MIR_VAR_TEMP);
   mir_build_store(g->mu, var, handle);

   mir_block_t new_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, mir_build_test(g->mu, handle), merge_bb, new_bb);

   mir_set_cursor(g->mu, new_bb, MIR_APPEND);

   int64_t key = ASSOC_KEY(ARRAY_KEY_WILDCARD, 0);
   if (vlog_has_type(dim)) {
      vlog_node_t type = vlog_type(dim);
      if (!vlog_is_key_type(type) || is_dependent_type(type))
         fatal_at(vlog_loc(dim), "sorry, associative arrays with an index of "
                  "this type are not supported");

      const type_info_t *ti = vlog_type_info(g, type);
      if (vlog_is_string(type))
         key = ASSOC_KEY(ARRAY_KEY_STRING, 32);
      else if (mir_get_signed(g->mu, ti->type))
         key = ASSOC_KEY(ARRAY_KEY_SIGNED, ti->size);
      else
         key = ASSOC_KEY(ARRAY_KEY_UNSIGNED, ti->size);
   }

   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   mir_value_t new =
      vlog_string_op(g, ASSOC_NEW, t_handle, 3,
                     mir_const(g->mu, t_offset, key),
                     mir_const(g->mu, t_offset, info->layout),
                     vlog_element_table(g, info));

   if (!vlog_is_zero_default(g, info))
      vlog_string_op(g, ASSOC_DEFAULT, t_handle, 3, new,
                     vlog_lower_default_element(g, info), zero);

   mir_build_store(g->mu, var, new);
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
   return mir_build_load(g->mu, var);
}

static void vlog_set_element(vlog_gen_t *g, const array_info_t *info,
                             mir_value_t ptr, vlog_select_t *select)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);

   select->obj        = ptr;
   select->dst_offset = zero;
   select->src_offset = zero;
   select->nelems     = info->nelems;
   select->size       = info->ti->size * info->nelems;
   select->count      = mir_const(g->mu, t_offset, select->size);
   select->type       = vlog_object_type(g, info->ti, info->nelems);
}

static mir_value_t vlog_element_address(vlog_gen_t *g, const array_info_t *info,
                                        mir_value_t address)
{
   mir_type_t t_pointer = mir_pointer_type(g->mu, info->ti->type);
   return mir_build_cast(g->mu, t_pointer, address);
}

static void vlog_select_entry(vlog_gen_t *g, const array_info_t *info,
                              vlog_node_t dim, mir_value_t index,
                              vlog_select_t *select)
{
   // Replace the select of an associative array by that of the element with
   // this index.  A store adds the element to the array.

   mir_type_t t_handle = vlog_handle_type(g);
   mir_type_t t_pointer = mir_pointer_type(g->mu, info->ti->type);

   int extra = 0;
   if (g->quiet)
      extra |= ASSOC_QUIET;
   if (g->no_alloc)
      extra |= ASSOC_NO_ALLOC;

   mir_value_t old = vlog_load_handle(g, select);
   mir_value_t handle = vlog_valid_handle(g, select, old), flags, address;
   mir_value_t key = vlog_lower_key(g, dim, index, extra, &flags);

   if (g->write) {
      handle = vlog_ensure_assoc(g, info, dim, handle);
      handle = vlog_string_op(g, ASSOC_OWN, t_handle, 3, handle, key, flags);
      vlog_store_handle(g, select, old, handle);
      address = vlog_string_op(g, ASSOC_OWNED, t_handle, 1, handle);
   }
   else
      address = vlog_string_op(g, ASSOC_FIND, t_handle, 3, handle, key, flags);

   mir_value_t var = mir_add_var(g->mu, t_pointer, MIR_NULL_STAMP,
                                 ident_uniq("ptr"), MIR_VAR_TEMP);

   mir_block_t found_bb = mir_add_block(g->mu);
   mir_block_t missing_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);

   mir_value_t test = mir_build_test(g->mu, address);

   if (g->write && g->want_owner)
      g->owner = mir_build_select(g->mu, t_handle, test, handle,
                                  vlog_empty_array(g));

   mir_build_cond(g->mu, test, found_bb, missing_bb);

   mir_set_cursor(g->mu, found_bb, MIR_APPEND);
   mir_build_store(g->mu, var, vlog_element_address(g, info, address));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, missing_bb, MIR_APPEND);
   mir_build_store(g->mu, var, vlog_lower_default_element(g, info));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);

   vlog_set_element(g, info, mir_build_load(g->mu, var), select);
}

static void vlog_select_element(vlog_gen_t *g, const array_info_t *info,
                                vlog_node_t dim, mir_value_t index,
                                vlog_select_t *select)
{
   // Replace the select of a dynamic array by that of one of its elements.
   // If the index is outside the bounds the result is a temporary with the
   // default value and a store to this has no effect.

   if (vlog_is_assoc_dim(dim)) {
      vlog_select_entry(g, info, dim, index, select);
      return;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_pointer = mir_pointer_type(g->mu, info->ti->type);
   mir_type_t t_handle = vlog_handle_type(g);

   mir_value_t var = mir_add_var(g->mu, t_pointer, MIR_NULL_STAMP,
                                 ident_uniq("ptr"), MIR_VAR_TEMP);

   mir_block_t inside_bb = mir_add_block(g->mu);
   mir_block_t outside_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);

   mir_value_t old = vlog_load_handle(g, select);
   mir_value_t handle = vlog_valid_handle(g, select, old);
   mir_value_t pos = vlog_array_index(g, index);

   open_array_t array;
   vlog_open_array(g, info, handle, &array);

   mir_value_t limit = g->write ? array.limit : array.count;
   mir_build_cond(g->mu, vlog_array_in_range(g, pos, limit),
                  inside_bb, outside_bb);

   mir_value_t owner = MIR_NULL_VALUE;
   if (g->write && g->want_owner) {
      owner = mir_add_var(g->mu, t_handle, MIR_NULL_STAMP,
                          ident_uniq("owner"), MIR_VAR_TEMP);
   }

   mir_set_cursor(g->mu, inside_bb, MIR_APPEND);
   mir_build_store(g->mu, var, vlog_array_element(g, info, &array, pos));
   if (!mir_is_null(owner))
      mir_build_store(g->mu, owner, handle);
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, outside_bb, MIR_APPEND);

   if (g->write) {
      // The array may be shared with another variable
      mir_value_t def = mir_const(g->mu, t_offset, 0);
      if (vlog_subkind(dim) == V_DIM_QUEUE) {
         handle = vlog_ensure_array(g, info, handle);
         def = vlog_lower_default_element(g, info);

         if (vlog_has_left(dim)) {
            const int64_t last = vlog_must_be_const(vlog_left(dim));
            mir_value_t fits =
               mir_build_cmp(g->mu, MIR_CMP_LEQ, pos,
                             mir_const(g->mu, t_offset, last));
            def = mir_build_select(g->mu, t_pointer, fits, def,
                                   mir_build_null(g->mu, t_pointer));
         }
      }

      handle = vlog_string_op(g, ARRAY_OWN, t_handle, 3, handle, pos, def);
      vlog_store_handle(g, select, old, handle);

      if (!mir_is_null(owner))
         mir_build_store(g->mu, owner, handle);

      vlog_open_array(g, info, handle, &array);

      mir_block_t owned_bb = mir_add_block(g->mu);
      outside_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, vlog_array_in_range(g, pos, array.count),
                     owned_bb, outside_bb);

      mir_set_cursor(g->mu, owned_bb, MIR_APPEND);
      mir_build_store(g->mu, var, vlog_array_element(g, info, &array, pos));
      mir_build_jump(g->mu, merge_bb);

      mir_set_cursor(g->mu, outside_bb, MIR_APPEND);
   }

   if (!mir_is_null(owner))
      mir_build_store(g->mu, owner, vlog_empty_array(g));

   mir_build_store(g->mu, var, vlog_lower_default_element(g, info));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);

   if (!mir_is_null(owner))
      g->owner = mir_build_load(g->mu, owner);

   vlog_set_element(g, info, mir_build_load(g->mu, var), select);
}

static void vlog_select_elements(vlog_gen_t *g, vlog_node_t value,
                                 const mir_value_t *indexes, int count,
                                 vlog_select_t *select)
{
   // Apply indexes to an object which has at least one dynamic dimension

   const vlog_shape_t shape = vlog_shape_of(value);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);

   const int nunpacked = vlog_shape_unpacked(shape);

   for (int i = 0; i < count; i++) {
      vlog_node_t dim = vlog_shape_dim(shape, i);
      if (dim != NULL && vlog_is_dynamic_dim(dim)) {
         const vlog_shape_t elem = {
            .decl = shape.decl,
            .skip = shape.skip + i + 1
         };

         array_info_t info;
         vlog_get_array_info(g, elem, &info);
         vlog_select_element(g, &info, dim, indexes[i], select);
         continue;
      }

      const unsigned scale = MAX(1, select->nelems);
      const unsigned dim_size =
         dim == NULL ? select->size / scale : vlog_size(dim);

      mir_value_t valid = vlog_select_valid(g, select);
      mir_value_t known = mir_build_defined(g->mu, indexes[i]);
      mir_value_t off = vlog_lower_array_off(g, dim, dim_size, indexes[i]);
      mir_value_t limit = mir_const(g->mu, t_offset, dim_size);
      mir_value_t in_range =
         mir_build_and(g->mu, known, vlog_array_in_range(g, off, limit));

      if (!mir_is_null(valid))
         in_range = mir_build_and(g->mu, valid, in_range);

      // Must not read outside the array
      off = mir_build_select(g->mu, t_offset, in_range, off, zero);

      assert(select->size % dim_size == 0);
      select->size /= dim_size;

      if (i < nunpacked && select->nelems > 1) {
         assert(select->nelems % dim_size == 0);
         select->nelems /= dim_size;
         select->obj =
            mir_build_array_ref(g->mu, select->obj,
                                vlog_scaled_index(g, off, select->nelems));
      }
      else {
         off = vlog_scaled_index(g, off, select->size);
         select->dst_offset =
            mir_build_add(g->mu, t_offset, select->dst_offset, off);
      }

      select->count = mir_build_select(g->mu, t_offset, in_range,
                                       mir_const(g->mu, t_offset, select->size),
                                       zero);
   }

   // Type of the part which was selected

   array_info_t info;
   const vlog_shape_t rest = {
      .decl = shape.decl,
      .skip = shape.skip + MIN(count, nunpacked)
   };
   vlog_get_array_info(g, rest, &info);

   if (!mir_points_to(g->mu, select->obj, MIR_TYPE_REAL))
      vlog_use_real_bits(g, &info);

   if (info.leaf == NULL)
      select->type = vlog_object_type(g, vlog_handle_info(g),
                                      select->size / 64);
   else if (select->size == info.ti->size)
      select->type = info.ti->type;
   else if (select->size > info.ti->size)
      select->type = vlog_object_type(g, info.ti,
                                      select->size / info.ti->size);
   else
      select->type = vlog_slice_type(g, info.ti->type, select->size, false);
}

static vlog_select_t vlog_lower_dynamic_select(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t value = vlog_value(v);

   vlog_select_t select;
   switch (vlog_kind(value)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_BIT_SELECT:
      select = vlog_lower_select(g, value);
      break;
   default:
      {
         // Result of a method or function
         mir_type_t t_offset = mir_offset_type(g->mu);
         mir_value_t zero = mir_const(g->mu, t_offset, 0);
         mir_value_t handle = vlog_lower_dynamic(g, value, true);

         select.obj        = handle;
         select.dst_offset = zero;
         select.src_offset = zero;
         select.size       = 64;
         select.nelems     = 1;
         select.count      = mir_const(g->mu, t_offset, 64);
         select.type       = mir_get_type(g->mu, handle);
      }
      break;
   }

   const int nparams = vlog_params(v);
   mir_value_t *indexes LOCAL = xmalloc_array(nparams, sizeof(mir_value_t));

   // The indexes are not part of the target of an assignment
   const bool save_write = g->write, save_owner = g->want_owner;
   const bool save_quiet = g->quiet, save_alloc = g->no_alloc;
   g->write = g->want_owner = g->quiet = g->no_alloc = false;

   const vlog_shape_t shape = vlog_shape_of(value);
   const int ndims = shape.slice ? 0 : vlog_shape_unpacked(shape);

   for (int i = 0; i < nparams; i++) {
      vlog_node_t dim = i < ndims ? vlog_shape_dim(shape, i) : NULL;
      indexes[i] = vlog_lower_index(g, dim, vlog_param(v, i));
   }

   g->write      = save_write;
   g->want_owner = save_owner;
   g->quiet      = save_quiet;
   g->no_alloc   = save_alloc;

   vlog_select_elements(g, value, indexes, nparams, &select);
   return select;
}

static vlog_select_t vlog_lower_property(vlog_gen_t *g, vlog_node_t decl,
                                         mir_value_t ptr)
{
   const type_info_t *ti = vlog_decl_info(g, decl);
   const unsigned nelems = vlog_total_elements(decl);
   const unsigned size = ti->size * nelems;

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);

   vlog_select_t result = {
      .obj        = ptr,
      .dst_offset = zero,
      .count      = mir_const(g->mu, t_offset, size),
      .src_offset = zero,
      .type       = vlog_object_type(g, ti, nelems),
      .size       = size,
      .nelems     = nelems,
   };
   return result;
}

static unsigned vlog_class_depth(vlog_node_t class)
{
   // Number of classes that this one extends

   unsigned depth = 0;
   while ((class = vlog_base_class(class)) != NULL)
      depth++;

   return depth;
}

static mir_type_t vlog_class_context(vlog_gen_t *g, vlog_node_t class)
{
   // Type of a pointer to the members of an object

   ident_t name = ident_prefix(vlog_ident2(class), vlog_ident(class), '.');
   return mir_context_type(g->mu, name);
}

static ident_t vlog_property_name(vlog_node_t d, unsigned depth)
{
   // The members with the same name in different classes are not related

   if (depth == 0)
      return vlog_ident(d);
   else
      return ident_sprintf("%s#%u", istr(vlog_ident(d)), depth);
}

static mir_value_t vlog_table_entry(vlog_gen_t *g, mir_value_t table,
                                    unsigned pos);

static mir_value_t vlog_checked_handle(vlog_gen_t *g, mir_type_t t_context,
                                       mir_value_t handle, vlog_node_t where)
{
   mir_value_t context = mir_build_cast(g->mu, t_context, handle);

   if (where != NULL && !mir_is_null(g->null_bb)) {
      // The object of an event control was removed during the wait
      mir_type_t t_handle = vlog_handle_type(g);
      mir_value_t null = mir_const_vec(g->mu, t_handle, 0, 0);
      mir_value_t cast = mir_build_cast(g->mu, t_handle, handle);
      mir_value_t test = mir_build_test(
         g->mu, mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_handle,
                                 cast, null));

      mir_block_t cont_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, test, g->null_bb, cont_bb);
      mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
   }
   else if (where != NULL) {
      mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(where));
      mir_build_null_check(g->mu, context, locus);
   }

   return context;
}

static mir_value_t vlog_class_pointer(vlog_gen_t *g, vlog_node_t class,
                                      mir_value_t handle, vlog_node_t where)
{
   return vlog_checked_handle(g, vlog_class_context(g, class), handle, where);
}

static mir_value_t vlog_lower_object(vlog_gen_t *g, vlog_node_t v)
{
   // Handle of the object on the left of a member name.  This is only read
   // even if the member is the target of an assignment.

   const bool save_write = g->write, save_owner = g->want_owner;
   const bool save_quiet = g->quiet, save_alloc = g->no_alloc;
   g->write = g->want_owner = g->quiet = g->no_alloc = false;

   mir_value_t handle = vlog_lower_rvalue(g, v);

   g->write      = save_write;
   g->want_owner = save_owner;
   g->quiet      = save_quiet;
   g->no_alloc   = save_alloc;

   return mir_build_cast(g->mu, vlog_handle_type(g), handle);
}

static vlog_select_t vlog_lower_class_member(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t decl = vlog_ref(v);
   vlog_node_t class = vlog_get_type(vlog_value(v));

   // Find the class that contains the declaration
   for (bool found = false; !found; ) {
      const int ndecls = vlog_decls(class);
      for (int i = 0; !found && i < ndecls; i++)
         found = vlog_decl(class, i) == decl;

      if (!found) {
         class = vlog_base_class(class);
         assert(class != NULL);
      }
   }

   mir_value_t handle = vlog_lower_object(g, vlog_value(v));
   mir_value_t context = vlog_class_pointer(g, class, handle, v);

   ident_t name = vlog_property_name(decl, vlog_class_depth(class));
   mir_value_t link =
      mir_build_link_var(g->mu, context, name, vlog_decl_info(g, decl)->type);

   return vlog_lower_property(g, decl, link);
}

static mir_value_t vlog_lower_package_var(vlog_gen_t *g, vlog_node_t decl)
{
   const type_info_t *ti = vlog_decl_info(g, decl);

   mir_type_t type = ti->signal;
   if (vlog_is_handle_object(decl)) {
      const int nelems = vlog_size(decl);
      type = ti->type;
      if (nelems > 1)
         type = mir_carray_type(g->mu, nelems, type);
   }

   return vlog_link_package_var(g, decl, vlog_ident(decl), type);
}

static void vlog_warn_reversed(const loc_t *loc, int64_t left, int64_t right)
{
   // The same select may be lowered more than once and in many instances

   static uint32_t last = 0;
   const uint32_t key = (loc->file_ref << 24) ^ (loc->first_line << 8)
      ^ loc->first_column ^ UINT32_C(0x80000000);
   if (relaxed_load(&last) == key)
      return;

   relaxed_store(&last, key);

   warn_at(loc, "part select [%"PRIi64":%"PRIi64"] has the opposite direction "
           "to the declaration and does not select any bits", left, right);
}

static mir_value_t vlog_lower_virtual_entry(vlog_gen_t *g, vlog_node_t v,
                                            mir_value_t *context)
{
   // Entry in the table of an interface instance for the object or
   // subroutine, see vlog_lower_virtual_table

   assert(vlog_is_virtual_ref(v));

   vlog_node_t type = vlog_value_type(vlog_value(v));
   vlog_node_t scope = vlog_virtual_scope(type);
   const int slot = vlog_virtual_slot(scope, vlog_ident(v));
   assert(slot >= 0);

   mir_value_t handle = vlog_lower_object(g, vlog_value(v));
   mir_type_t t_context =
      mir_context_type(g->mu, vlog_instance_value_name());
   vlog_checked_handle(g, t_context, handle, v);

   if (context != NULL)
      *context = vlog_table_entry(g, handle, 2 * slot + 1);

   return vlog_table_entry(g, handle, 2 * slot);
}

static mir_value_t vlog_bind_hier_ref(vlog_gen_t *g, vlog_node_t v,
                                      mir_type_t type, mir_stamp_t stamp)
{
   assert(vlog_kind(v) == V_HIER_REF);

   if (vlog_is_virtual_ref(v)) {
      mir_value_t entry = vlog_lower_virtual_entry(g, v, NULL);
      mir_type_t pointer = mir_get_class(g->mu, type) == MIR_TYPE_CARRAY
         ? mir_get_pointer(g->mu, type) : mir_pointer_type(g->mu, type);
      return mir_build_cast(g->mu, pointer, entry);
   }
   else if (vlog_ident(vlog_ref(v)) == vlog_instance_value_name()
            && !vlog_is_instance_value(v))
      fatal_at(vlog_loc(v), "sorry, %pQ in another instance cannot be used "
               "here", vlog_ident(v));

   // A subroutine may be called from another instance but its names are
   // relative to the instance which contains it
   mir_value_t context = mir_const(g->mu, mir_offset_type(g->mu), 0);
   const mir_unit_kind_t kind = mir_get_kind(g->mu);
   if (kind == MIR_UNIT_FUNCTION || kind == MIR_UNIT_PROCEDURE
       || (kind == MIR_UNIT_PROCESS && g->fork != NULL)) {
      const int hops = mir_find_instance(g->mu);
      if (hops > 0 && !g->constfunc)
         context = mir_build_context_upref(g->mu, hops);
   }

   mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(v));
   return mir_build_bind_external(g->mu, locus, mir_get_parent(g->mu), type,
                                  stamp, &context, 1);
}

static vlog_select_t vlog_lower_select(vlog_gen_t *g, vlog_node_t v)
{
   PUSH_DEBUG_INFO(g->mu, v);

   switch (vlog_kind(v)) {
   case V_REF:
      {
         mir_type_t t_offset = mir_offset_type(g->mu);
         mir_value_t zero = mir_const(g->mu, t_offset, 0);

         vlog_node_t decl = vlog_ref(v);
         switch (vlog_kind(decl)) {
         case V_PORT_DECL:
            decl = vlog_ref(decl);
            break;
         case V_PARAM_DECL:
         case V_LOCALPARAM:
         case V_ENUM_NAME:
            {
               const type_info_t *ti = vlog_decl_info(g, decl);

               mir_value_t cast;
               if (vlog_kind(decl) == V_LOCALPARAM && vlog_ranges(decl) > 0)
                  cast = vlog_lower_array_param(g, decl, ti);
               else
                  cast = vlog_lower_as_object(g, vlog_value(decl), ti);

               const unsigned nelems = vlog_total_elements(decl);
               const unsigned size = ti->size * nelems;

               vlog_select_t result = {
                  .obj        = cast,
                  .type       = vlog_object_type(g, ti, nelems),
                  .dst_offset = zero,
                  .count      = mir_const(g->mu, t_offset, size),
                  .src_offset = zero,
                  .size       = size,
               };
               return result;
            }
         default:
            break;
         }

         int hops;
         mir_value_t var = mir_search_object(g->mu, decl, &hops);
         mir_value_t ptr = var;
         if (!mir_is_null(var))
            ;
         else if (vlog_is_package_var(decl))
            ptr = vlog_lower_package_var(g, decl);
         else if (vlog_package_subr(g, decl) != NULL)
            ptr = vlog_link_package_local(g, decl);
         else {
            mir_dump(g->mu);
            fatal_trace("missing variable for %pK %pi", decl, vlog_ident(decl));
         }

         if (mir_is_null(var))
            ;
         else if (hops > 0)
            ptr = mir_build_var_upref(g->mu, hops, var.id);
         else if (mir_points_to(g->mu, ptr, MIR_TYPE_POINTER))
            ptr = mir_build_load(g->mu, ptr);   // Used in a fork or reference

         mir_value_t nets = ptr;
         if (mir_points_to(g->mu, ptr, MIR_TYPE_SIGNAL))
            nets = mir_build_load(g->mu, ptr);

         const type_info_t *ti = vlog_decl_info(g, decl);

         // The net of a port may be declared without the dimensions
         const unsigned nelems = vlog_total_elements(vlog_ref(v));
         const unsigned size = ti->size * nelems;

         vlog_select_t result = {
            .obj        = nets,
            .type       = vlog_object_type(g, ti, nelems),
            .dst_offset = zero,
            .count      = mir_const(g->mu, t_offset, size),
            .src_offset = zero,
            .size       = size,
            .nelems     = mir_is_signal(g->mu, nets) ? 0 : nelems,
         };
         return result;
      }

   case V_HIER_REF:
      {
         if (!vlog_has_ref(v))
            fatal_at(vlog_loc(v), "unbound hierarchical reference");

         vlog_node_t decl = vlog_ref(v);
         const type_info_t *ti = vlog_decl_info(g, decl);
         const unsigned nelems = vlog_total_elements(decl);

         const bool is_handle = vlog_is_handle_object(decl);
         mir_type_t type = ti->signal;
         if (is_handle) {
            // The variable is not a signal
            type = ti->type;
            if (nelems > 1)
               type = mir_carray_type(g->mu, nelems, type);
         }

         mir_value_t ptr = vlog_bind_hier_ref(g, v, type, ti->stamp);

         mir_type_t t_offset = mir_offset_type(g->mu);
         mir_value_t zero = mir_const(g->mu, t_offset, 0);

         const unsigned size = ti->size * nelems;

         vlog_select_t result = {
            .obj        = is_handle ? ptr : mir_build_load(g->mu, ptr),
            .type       = vlog_object_type(g, ti, nelems),
            .dst_offset = zero,
            .count      = mir_const(g->mu, t_offset, size),
            .src_offset = zero,
            .size       = size,
            .nelems     = is_handle ? nelems : 0,
         };
         return result;
      }
   case V_BIT_SELECT:
      {
         vlog_node_t value = vlog_value(v);

         const vlog_shape_t shape = vlog_shape_of(value);
         if (shape.decl != NULL && vlog_has_dynamic_dims(shape.decl))
            return vlog_lower_dynamic_select(g, v);

         const bool is_method = vlog_kind(value) == V_ARRAY_METHOD;

         assert(vlog_kind(value) == V_REF || vlog_kind(value) == V_MEMBER_REF
                || vlog_kind(value) == V_HIER_REF || is_method);

         vlog_select_t prefix = vlog_lower_select(g, value);

         vlog_node_t decl = is_method ? vlog_type(value) : vlog_ref(value);
         const bool in_class = !is_method && vlog_is_class_member(value);
         const int nunpacked = !is_method
            && (vlog_kind(decl) == V_LOCAL_DECL || in_class
                || vlog_is_handle_object(decl)) ? vlog_ranges(decl) : 0;
         const int nparams = vlog_params(v);

         const bool unpacked_var =
            nunpacked > 0 && (mir_points_to_vector(g->mu, prefix.obj));

         mir_type_t t_offset = mir_offset_type(g->mu);
         mir_value_t zero = mir_const(g->mu, t_offset, 0);
         mir_value_t array_off = zero, bit_off = prefix.dst_offset;

         mir_value_t in_range =
            mir_build_cmp(g->mu, MIR_CMP_NEQ, prefix.count, zero);

         // The elements keep the type in the declaration
         mir_type_t base_type = prefix.type;
         unsigned elems = 1, size = prefix.size, elem_size = prefix.size;
         if ((vlog_kind(value) != V_MEMBER_REF || in_class) && !is_method
             && vlog_is_array(value)) {
            const type_info_t *ti = vlog_decl_info(g, decl);
            elem_size = ti->size;

            if (mir_get_class(g->mu, ti->type) == MIR_TYPE_VEC2)
               base_type = ti->type;

            if (unpacked_var) {
               elems = vlog_size(decl);
               size = elem_size;
            }
         }

         for (int i = 0; i < nparams; i++) {
            vlog_node_t dim = vlog_get_dim(value, i);

            const unsigned dim_size = dim == NULL ? size : vlog_size(dim);
            const bool unpacked_dim = dim != NULL
               && unpacked_var && vlog_subkind(dim) == V_DIM_UNPACKED;

            if (unpacked_dim) {
               assert(elems % dim_size == 0);
               elems /= dim_size;
            }
            else {
               assert(size % dim_size == 0);
               size /= dim_size;
            }

            mir_value_t index = vlog_lower_rvalue(g, vlog_param(v, i));
            mir_value_t this_off =
               vlog_lower_array_off(g, dim, dim_size, index);
            mir_value_t known = mir_build_defined(g->mu, index);

            mir_value_t count = mir_const(g->mu, t_offset, dim_size);
            mir_value_t cmp_low =
               mir_build_cmp(g->mu, MIR_CMP_GEQ, this_off, zero);
            mir_value_t cmp_high =
               mir_build_cmp(g->mu, MIR_CMP_LT, this_off, count);
            mir_value_t this_in_range = mir_build_and(g->mu, cmp_low, cmp_high);
            this_in_range = mir_build_and(g->mu, known, this_in_range);

            const unsigned scale_by = unpacked_dim ? elems : size;
            if (scale_by != 1) {
               mir_value_t scale = mir_const(g->mu, t_offset, scale_by);
               this_off = mir_build_mul(g->mu, t_offset, this_off, scale);
            }

            in_range = mir_build_and(g->mu, in_range, this_in_range);
            if (unpacked_dim)
               array_off = mir_build_add(g->mu, t_offset, array_off, this_off);
            else
               bit_off = mir_build_add(g->mu, t_offset, bit_off, this_off);
         }

         mir_value_t count = mir_build_select(g->mu, t_offset, in_range,
                                              mir_const(g->mu, t_offset, size),
                                              zero);

         mir_value_t obj = prefix.obj;
         if (unpacked_var) {
            // Must not read outside the array
            array_off = mir_build_select(g->mu, t_offset, in_range, array_off,
                                         zero);
            obj = mir_build_array_ref(g->mu, prefix.obj, array_off);

            if (elems > 1) {
               size *= elems;
               count = mir_build_select(g->mu, t_offset, in_range,
                                        mir_const(g->mu, t_offset, size),
                                        zero);
            }
         }

         vlog_select_t result = {
            .obj        = obj,
            .dst_offset = bit_off,
            .count      = count,
            .src_offset = mir_const(g->mu, t_offset, 0),
            .type       = size == elem_size
                              && mir_is_string(g->mu, base_type)
                              ? base_type
                              : vlog_slice_type(g, base_type, size,
                                                size <= elem_size
                                                && vlog_is_signed(v)),
            .size       = size,
            .nelems     = elems,
         };
         return result;
      }
   case V_PART_SELECT:
      {
         vlog_node_t value = vlog_value(v);
         vlog_select_t prefix = vlog_lower_select(g, value);

         const vlog_range_kind_t kind = vlog_subkind(v);

         vlog_node_t dim = vlog_get_dim(value, 0);
         const unsigned dim_size = dim == NULL ? prefix.size : vlog_size(dim);

         mir_value_t index = vlog_lower_rvalue(g, vlog_left(v));
         mir_value_t base = vlog_lower_array_off(g, dim, dim_size, index);

         mir_value_t off = base;
         const unsigned nelems = vlog_size(v);
         const bool is_up = dim != NULL && vlog_is_up(dim);
         bool reversed = false;
         if (kind == V_RANGE_CONST) {
            // Not an error as the statement may be unreachable for the
            // values of the parameters
            int64_t left, right;
            reversed = vlog_get_const(vlog_left(v), &left)
               && vlog_get_const(vlog_right(v), &right)
               && left != right && (left < right) != is_up;

            if (reversed)
               vlog_warn_reversed(vlog_loc(v), left, right);
         }
         else {
            const bool same_dir = (kind == V_RANGE_POS && is_up)
               || (kind == V_RANGE_NEG && !is_up);

            if (!same_dir) {
               mir_type_t t_offset = mir_offset_type(g->mu);
               mir_value_t adj = mir_const(g->mu, t_offset, nelems - 1);
               off = mir_build_sub(g->mu, t_offset, base, adj);
            }
         }

         mir_type_t t_offset = mir_offset_type(g->mu);

         assert(prefix.size % dim_size == 0);

         const unsigned stride = prefix.size / dim_size;
         const unsigned size = nelems * stride;

         if (stride != 1) {
            mir_value_t scale = mir_const(g->mu, t_offset, stride);
            off = mir_build_mul(g->mu, t_offset, off, scale);
         }

         mir_value_t zero = mir_const(g->mu, t_offset, 0);
         mir_value_t count = mir_const(g->mu, t_offset, size);
         mir_value_t high = mir_build_add(g->mu, t_offset, off, count);

         mir_value_t prefix_valid_high =
            mir_build_add(g->mu, t_offset, prefix.src_offset, prefix.count);

         mir_value_t valid_start =
            vlog_lower_offset_max(g, off, prefix.src_offset);
         mir_value_t valid_stop =
            vlog_lower_offset_min(g, high, prefix_valid_high);
         mir_value_t raw_count =
            mir_build_sub(g->mu, t_offset, valid_stop, valid_start);
         mir_value_t valid_count = vlog_lower_offset_max(g, raw_count, zero);

         if (kind != V_RANGE_CONST) {
            mir_value_t known = mir_build_defined(g->mu, index);
            valid_count = mir_build_select(g->mu, t_offset, known, valid_count,
                                           zero);
         }
         else if (reversed)
            valid_count = zero;

         mir_value_t value_offset =
            mir_build_sub(g->mu, t_offset, valid_start, off);

         mir_value_t dst_offset =
            mir_build_add(g->mu, t_offset, prefix.dst_offset,
                          mir_build_sub(g->mu, t_offset,
                                        valid_start, prefix.src_offset));

         vlog_select_t result = {
            .obj        = prefix.obj,
            .dst_offset = dst_offset,
            .count      = valid_count,
            .src_offset = value_offset,
            .type       = vlog_slice_type(g, prefix.type, size, false),
            .size       = size,
            .nelems     = prefix.nelems,
         };
         return result;
      }
   case V_STREAM:
      fatal_at(vlog_loc(v), "sorry, a streaming concatenation cannot be used "
               "as the target here");
   case V_ARRAY_METHOD:
      {
         // Part of the element returned by a method such as pop_front
         if (!vlog_has_type(v) || vlog_is_dynamic(v))
            CANNOT_HANDLE(v);

         const type_info_t *ti = vlog_element_info(g, vlog_type(v));

         mir_type_t t_offset = mir_offset_type(g->mu);
         mir_value_t zero = mir_const(g->mu, t_offset, 0);

         vlog_select_t result = {
            .obj        = vlog_lower_as_object(g, v, ti),
            .type       = ti->type,
            .dst_offset = zero,
            .count      = mir_const(g->mu, t_offset, ti->size),
            .src_offset = zero,
            .size       = ti->size,
         };
         return result;
      }
   case V_MEMBER_REF:
      {
         vlog_node_t decl = vlog_ref(v);
         if (vlog_is_class_member(v))
            return vlog_lower_class_member(g, v);

         vlog_select_t prefix = vlog_lower_select(g, vlog_value(v));

         const type_info_t *ti = vlog_element_info(g, vlog_type(decl));
         vlog_node_t type = vlog_get_type(vlog_value(v));

         mir_type_t t_offset = mir_offset_type(g->mu);
         mir_value_t offset =
            mir_const(g->mu, t_offset, vlog_member_offset(type, decl));
         mir_value_t dst_offset =
            mir_build_add(g->mu, t_offset, prefix.dst_offset, offset);

         // The prefix may be an out-of-range element of an array
         mir_value_t count = mir_const(g->mu, t_offset, ti->size);
         int64_t prefix_count;
         if (!mir_get_const(g->mu, prefix.count, &prefix_count)
             || prefix_count == 0) {
            mir_value_t zero = mir_const(g->mu, t_offset, 0);
            mir_value_t valid =
               mir_build_cmp(g->mu, MIR_CMP_NEQ, prefix.count, zero);
            count = mir_build_select(g->mu, t_offset, valid, count, zero);
         }

         vlog_select_t result = {
            .obj        = prefix.obj,
            .dst_offset = dst_offset,
            .count      = count,
            .src_offset = mir_const(g->mu, t_offset, 0),
            .type       = vlog_slice_type(g, prefix.type, ti->size,
                                          mir_get_signed(g->mu, ti->type)),
            .size       = ti->size,
            .nelems     = prefix.nelems,
         };
         return result;
      }
   default:
      CANNOT_HANDLE(v);
   }
}

static unsigned vlog_count_lvalues(vlog_node_t v)
{
   if (vlog_kind(v) != V_CONCAT)
      return 1;

   unsigned count = 0;
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      count += vlog_count_lvalues(vlog_param(v, i));

   return count;
}

static void vlog_lower_lvalues(vlog_gen_t *g, vlog_node_t v,
                               vlog_select_t *lvalues, vlog_node_t *nodes,
                               unsigned *index)
{
   if (vlog_kind(v) == V_CONCAT) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++)
         vlog_lower_lvalues(g, vlog_param(v, i), lvalues, nodes, index);
   }
   else {
      lvalues[*index] = vlog_lower_select(g, v);
      if (nodes != NULL)
         nodes[*index] = v;
      (*index)++;
   }
}

static mir_type_t vlog_assign_context(vlog_gen_t *g, mir_type_t type,
                                      vlog_node_t rhs)
{
   // Assignment context propagates width but not signedness

   mir_class_t class = mir_get_class(g->mu, type);
   if (class != MIR_TYPE_VEC2 && class != MIR_TYPE_VEC4)
      return type;

   const bool is_signed = vlog_is_signed(rhs);
   if (is_signed == mir_get_signed(g->mu, type) || mir_is_string(g->mu, type))
      return type;

   const int size = mir_get_size(g->mu, type);

   if (class == MIR_TYPE_VEC2)
      return mir_vec2_type(g->mu, size, is_signed);
   else
      return mir_vec4_type(g->mu, size, is_signed);
}

static mir_type_t vlog_target_type(vlog_gen_t *g, vlog_node_t target,
                                   const vlog_select_t *lvalue)
{
   // A string or a real number in a structure or array is stored like any
   // other vector

   if (vlog_is_string(target))
      return mir_vstring_type(g->mu);
   else if (vlog_is_real_element(target)) {
      // This is replaced by the bits when it is stored
      return vlog_is_short_type(target)
         ? vlog_shortreal_type(g) : mir_double_type(g->mu);
   }
   else
      return lvalue->type;
}

static mir_value_t vlog_stored_value(vlog_gen_t *g, const vlog_select_t *lvalue,
                                     mir_value_t value)
{
   // Convert a real number assigned to part of a vector

   if (mir_is(g->mu, value, MIR_TYPE_REAL)
       && mir_get_class(g->mu, lvalue->type) != MIR_TYPE_REAL)
      return vlog_real_to_bits(g, lvalue->type, value);
   else
      return value;
}

static mir_value_t vlog_lower_as_type(vlog_gen_t *g, vlog_node_t v,
                                      mir_type_t type)
{
   // Evaluate the expression as if it was assigned to a variable of the
   // given type, see 1800-2023 section 10.8

   mir_type_t context = vlog_assign_context(g, type, v);
   mir_value_t value = vlog_lower_with_context(g, v, context);
   return vlog_lower_cast(g, type, value);
}

static mir_value_t vlog_lower_known_bits(vlog_gen_t *g, mir_value_t value)
{
   // Two-state variables over 64 bits are stored as four-state vectors so
   // X and Z bits must be converted to zero explicitly

   mir_type_t type = mir_get_type(g->mu, value);
   const int size = mir_get_size(g->mu, type);

   mir_block_t unknown_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);

   mir_value_t var = mir_add_var(g->mu, type, MIR_NULL_STAMP,
                                 ident_uniq("known"), MIR_VAR_TEMP);
   mir_build_store(g->mu, var, value);

   mir_value_t defined = mir_build_defined(g->mu, value);
   mir_build_cond(g->mu, defined, merge_bb, unknown_bb);

   mir_set_cursor(g->mu, unknown_bb, MIR_APPEND);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t result = value;

   for (int i = 0; i < size; i += 64) {
      const int part_size = MIN(size - i, 64);
      mir_type_t t_vec4 = mir_vec4_type(g->mu, part_size, false);
      mir_type_t t_vec2 = mir_vec2_type(g->mu, part_size, false);

      mir_value_t pos = mir_const(g->mu, t_offset, i);
      mir_value_t part = mir_build_extract(g->mu, t_vec4, value, pos);
      mir_value_t known = mir_build_cast(g->mu, t_vec2, part);
      mir_value_t cast = mir_build_cast(g->mu, t_vec4, known);
      result = mir_build_insert(g->mu, cast, result, pos);
   }

   mir_build_store(g->mu, var, result);
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);

   return mir_build_load(g->mu, var);
}

static void vlog_check_condition(vlog_gen_t *g, mir_value_t value)
{
   // The result of the conditional operator with dynamic arrays inside a
   // structure or another array cannot be merged

   if (!mir_is(g->mu, value, MIR_TYPE_VEC4))
      return;

   mir_block_t known_bb = mir_add_block(g->mu);
   mir_block_t unknown_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, mir_build_defined(g->mu, value), known_bb,
                  unknown_bb);

   mir_set_cursor(g->mu, unknown_bb, MIR_APPEND);
   vlog_string_op(g, ARRAY_CHECK, vlog_handle_type(g), 2, vlog_empty_array(g),
                  mir_const(g->mu, mir_offset_type(g->mu), -1));
   mir_build_jump(g->mu, known_bb);

   mir_set_cursor(g->mu, known_bb, MIR_APPEND);
}

static array_type_t vlog_shape_array(vlog_shape_t shape)
{
   array_type_t result = { .shape = shape };

   vlog_node_t dim = NULL;
   if (shape.decl != NULL && vlog_shape_unpacked(shape) > 0)
      dim = vlog_shape_dim(shape, 0);
   else if (!shape.slice)
      result.shape.decl = NULL;

   if (dim != NULL) {
      result.elem    = vlog_shape_elem(shape);
      result.dynamic = shape.slice || vlog_is_dynamic_dim(dim);

      if (result.dynamic)
         result.dim = dim;
      else
         result.size = vlog_size(dim);
   }

   return result;
}

static array_type_t vlog_queue_of(vlog_shape_t elem)
{
   // Type of a temporary queue

   const array_type_t result = {
      .shape   = elem,
      .elem    = elem,
      .dynamic = true,
   };
   return result;
}

static array_type_t vlog_array_type(vlog_node_t v)
{
   // Type of an expression, object or data type which may be an array

   switch (vlog_kind(v)) {
   case V_COND_EXPR:
      if (!vlog_is_dynamic(v))
         return vlog_array_type(vlog_is_array(vlog_left(v)) ? vlog_left(v)
                                : vlog_right(v));
      break;
   case V_PART_SELECT:
      if (!vlog_is_dynamic(v) && vlog_is_array(v)) {
         array_type_t result = vlog_array_type(vlog_value(v));
         result.size = vlog_size(v);
         return result;
      }
      break;
   default:
      break;
   }

   return vlog_shape_array(vlog_shape_of(v));
}

static bool vlog_is_array_copy(vlog_node_t to, vlog_node_t v)
{
   return vlog_is_dynamic(to) || vlog_is_dynamic(v);
}

static mir_value_t vlog_lower_as_object(vlog_gen_t *g, vlog_node_t v,
                                        const type_info_t *ti)
{
   if (!mir_is_null(ti->real) && !vlog_is_array(v)) {
      mir_value_t real = vlog_lower_as_type(g, v, ti->real);
      return vlog_real_to_bits(g, ti->type, real);
   }

   mir_value_t value = vlog_lower_as_type(g, v, ti->type);

   if (ti->twostate && ti->size > 64)
      return vlog_lower_known_bits(g, value);
   else
      return value;
}

static mir_value_t vlog_lower_as_decl(vlog_gen_t *g, vlog_node_t decl,
                                      vlog_node_t v, const type_info_t *ti);

static mir_value_t vlog_lower_initial_value(vlog_gen_t *g, vlog_node_t decl,
                                            vlog_node_t value,
                                            const type_info_t *ti)
{
   // Value assigned to a whole variable, net or port when it is declared
   // or connected

   if (vlog_is_array_copy(decl, value))
      return vlog_lower_as_decl(g, decl, value, ti);

   const unsigned nelems = vlog_total_elements(decl);
   if (nelems == 1)
      return vlog_lower_as_object(g, value, ti);

   vlog_check_array_size(decl, value);

   mir_type_t type = vlog_object_type(g, ti, nelems);
   mir_value_t result = vlog_lower_as_type(g, value, type);

   if (ti->twostate && ti->size * nelems > 64)
      return vlog_lower_known_bits(g, result);
   else
      return result;
}

static bool vlog_is_twostate(vlog_gen_t *g, vlog_node_t v)
{
   const vlog_shape_t shape = vlog_shape_of(v);
   if (shape.decl != NULL && vlog_has_dynamic_dims(shape.decl)) {
      array_info_t info;
      vlog_get_array_info(g, shape, &info);
      return info.ti->twostate;
   }

   switch (vlog_kind(v)) {
   case V_REF:
   case V_MEMBER_REF:
      return vlog_decl_info(g, vlog_ref(v))->twostate;
   case V_BIT_SELECT:
   case V_PART_SELECT:
      return vlog_is_twostate(g, vlog_value(v));
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (!vlog_is_twostate(g, vlog_param(v, i)))
               return false;
         }

         return true;
      }
   default:
      return false;
   }
}

static mir_value_t vlog_lower_known_parts(vlog_gen_t *g, vlog_node_t target,
                                          mir_value_t value, int *offset)
{
   // Convert the bits assigned to the two-state parts of a concatenation

   if (vlog_kind(target) == V_CONCAT) {
      const int nparams = vlog_params(target);
      for (int i = 0; i < nparams; i++)
         value = vlog_lower_known_parts(g, vlog_param(target, i), value,
                                        offset);

      return value;
   }

   const int size = vlog_width(target);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t pos = mir_const(g->mu, t_offset, *offset);
   *offset += size;

   if (!vlog_is_twostate(g, target))
      return value;

   mir_type_t t_vec4 = mir_vec4_type(g->mu, size, false);
   mir_value_t part = mir_build_extract(g->mu, t_vec4, value, pos);
   mir_value_t known = vlog_lower_assign_cast(g, target, t_vec4, part);
   return mir_build_insert(g->mu, known, value, pos);
}

static mir_value_t vlog_lower_assign_cast(vlog_gen_t *g, vlog_node_t target,
                                          mir_type_t type, mir_value_t value)
{
   // Two-state members and concatenations may be stored in four-state
   // vectors

   if (mir_get_class(g->mu, type) == MIR_TYPE_VEC4) {
      const int size = mir_get_size(g->mu, type);
      if (!vlog_is_twostate(g, target)) {
         if (vlog_kind(target) == V_CONCAT) {
            int offset = 0;
            value = vlog_lower_cast(g, type, value);
            return vlog_lower_known_parts(g, target, value, &offset);
         }
      }
      else if (size <= 64)
         value = vlog_lower_cast(g, mir_vec2_type(g->mu, size, false), value);
      else
         return vlog_lower_known_bits(g, vlog_lower_cast(g, type, value));
   }

   return vlog_lower_cast(g, type, value);
}

static mir_value_t vlog_unpack_temp(vlog_gen_t *g, mir_value_t value)
{
   const int size = mir_get_size(g->mu, mir_get_type(g->mu, value));
   mir_type_t t_elem = mir_logic_type(g->mu);
   mir_type_t t_array = mir_carray_type(g->mu, size, t_elem);
   mir_value_t tmp = mir_add_var(g->mu, t_array, MIR_NULL_STAMP,
                                 ident_uniq("tmp"), MIR_VAR_TEMP);

   if (size > 1)
      return mir_build_unpack(g->mu, value, 0, tmp);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   mir_value_t ptr = mir_build_array_ref(g->mu, tmp, zero);
   mir_value_t bit = mir_build_unpack(g->mu, value, 0, MIR_NULL_VALUE);
   mir_build_store(g->mu, ptr, bit);
   return ptr;
}

static void vlog_lower_partial_store(vlog_gen_t *g, const vlog_select_t *lvalue,
                                     mir_value_t value, mir_value_t pos)
{
   // Only some of the selected bits are inside the bounds of the variable

   mir_value_t cur = vlog_load_object(g, lvalue);
   mir_value_t dst = vlog_unpack_temp(g, cur);
   mir_value_t src = vlog_unpack_temp(g, value);

   mir_build_copy(g->mu, mir_build_array_ref(g->mu, dst, lvalue->dst_offset),
                  mir_build_array_ref(g->mu, src, pos), lvalue->count);

   mir_value_t new = mir_build_pack(g->mu, mir_get_type(g->mu, cur), dst);
   vlog_store_object(g, lvalue->obj, lvalue->nelems, new);
}

static void vlog_check_array_type(vlog_node_t where, const array_type_t *type)
{
   if (type->shape.decl == NULL)
      fatal_at(vlog_loc(where), "sorry, this expression cannot be used as a "
               "dynamic array");
}

static bool vlog_holds_arrays(vlog_node_t v)
{
   // True if the value of an expression is a structure or an array of
   // fixed size with dynamic arrays inside

   const vlog_shape_t shape = vlog_shape_of(v);
   if (shape.decl != NULL && vlog_has_dynamic_dims(shape.decl)) {
      const int nunpacked = vlog_shape_unpacked(shape);
      for (int i = 0; i < nunpacked; i++) {
         if (vlog_is_dynamic_dim(vlog_shape_dim(shape, i)))
            return i > 0;
      }

      if (nunpacked > 0)
         ;
      else if (vlog_kind(v) == V_BIT_SELECT && !vlog_is_element(v))
         return false;   // Bit or character

      return vlog_has_handles(vlog_shape_leaf(shape));
   }

   vlog_node_t type;
   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
      return vlog_has_ref(v) && vlog_holds_arrays(vlog_ref(v));
   case V_BIT_SELECT:
   case V_USER_FCALL:
   case V_OP_ASSIGN:
   case V_PATTERN_EXPR:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_TF_PORT_DECL:
   case V_FUNC_DECL:
      type = vlog_get_type(v);
      break;
   case V_PART_SELECT:   // Must be a slice of an array
      return vlog_is_array(v) && vlog_holds_arrays(vlog_value(v));
   case V_COND_EXPR:
      return vlog_holds_arrays(vlog_left(v))
         || vlog_holds_arrays(vlog_right(v));
   case V_CAST:
      type = vlog_subkind(v) == V_CAST_TYPE ? vlog_type(v) : NULL;
      break;
   default:
      return false;
   }

   return type != NULL && vlog_has_handles(type);
}

static mir_value_t vlog_share_value(vlog_gen_t *g, vlog_shape_t shape,
                                    mir_value_t value)
{
   // Called when the value of a structure or array which has dynamic arrays
   // inside is copied

   mir_type_t type = mir_get_type(g->mu, value);
   const unsigned size = mir_get_size(g->mu, type);

   if (size == 64) {
      mir_type_t t_handle = vlog_handle_type(g);
      value = mir_build_cast(g->mu, t_handle, value);
      value = vlog_string_op(g, ARRAY_SHARE, t_handle, 1, value);
      return mir_build_cast(g->mu, type, value);
   }

   mir_value_t table = vlog_handle_table(g, shape, size);
   return vlog_string_op(g, ARRAY_SHARE_VALUE, type, 2, value, table);
}

static mir_value_t vlog_lower_element(vlog_gen_t *g, const array_info_t *info,
                                      vlog_node_t v)
{
   // Evaluate an expression which is assigned to an element

   const vlog_shape_t elem = info->elem;
   if (vlog_shape_dynamic(elem) || vlog_is_dynamic(v)) {
      const array_type_t type = vlog_shape_array(elem);
      return vlog_lower_to_array(g, &type, v, false);
   }
   else if (info->nelems == 1)
      return vlog_lower_as_object(g, v, info->ti);

   mir_type_t type = vlog_object_type(g, info->ti, info->nelems);
   mir_value_t value = vlog_lower_as_type(g, v, type);

   if (info->ti->twostate && mir_get_size(g->mu, type) > 64
       && info->leaf != NULL)
      return vlog_lower_known_bits(g, value);
   else
      return value;
}

static mir_value_t vlog_element_value(vlog_gen_t *g, const array_info_t *info,
                                      mir_value_t ptr)
{
   const vlog_select_t select = { .obj = ptr, .nelems = info->nelems };
   return vlog_load_object(g, &select);
}

static mir_value_t vlog_element_pointer(vlog_gen_t *g, const array_info_t *info,
                                        mir_value_t value)
{
   // Copy the value of an element to memory

   mir_value_t ptr = vlog_add_element(g, info);
   vlog_store_object(g, ptr, info->nelems, value);
   return ptr;
}

static mir_value_t vlog_trim_queue(vlog_gen_t *g, const array_type_t *type,
                                   mir_value_t handle)
{
   // The elements after the largest index of a bounded queue are discarded,
   // see 1800-2023 section 7.10.5

   vlog_node_t dim = type->dim;
   if (dim == NULL || vlog_subkind(dim) != V_DIM_QUEUE || !vlog_has_left(dim))
      return handle;

   const int64_t largest = vlog_must_be_const(vlog_left(dim));
   if (largest < 0)
      fatal_at(vlog_loc(dim), "the largest index of a queue cannot be "
               "negative");

   mir_value_t last = mir_const(g->mu, mir_offset_type(g->mu), largest);
   return vlog_string_op(g, ARRAY_TRIM, vlog_handle_type(g), 2, handle, last);
}

static mir_value_t vlog_convert_array(vlog_gen_t *g, vlog_node_t where,
                                      const array_type_t *to,
                                      const array_type_t *from,
                                      mir_value_t value)
{
   // Convert between dynamic arrays and arrays of fixed size

   if (!to->dynamic && !from->dynamic)
      return value;

   vlog_check_array_type(where, to);
   vlog_check_array_type(where, from);

   array_info_t to_info, from_info;
   vlog_get_array_info(g, to->elem, &to_info);
   vlog_get_array_info(g, from->elem, &from_info);

   vlog_use_real_bits(g, &to_info);
   vlog_use_real_bits(g, &from_info);

   mir_type_t to_type = to_info.ti->type, from_type = from_info.ti->type;
   if (to_info.layout != from_info.layout
       || to_info.ti->size != from_info.ti->size
       || mir_get_class(g->mu, to_type) != mir_get_class(g->mu, from_type)
       || mir_is_null(to_info.ti->real) != mir_is_null(from_info.ti->real)
       || mir_is_string(g->mu, to_type) != mir_is_string(g->mu, from_type))
      fatal_at(vlog_loc(where), "the elements of the arrays have different "
               "types");

   if (to->dynamic && from->dynamic)
      return vlog_trim_queue(g, to, value);

   mir_type_t t_offset = mir_offset_type(g->mu);
   const unsigned count = to->dynamic ? from->size : to->size;
   const unsigned nscalars = count * to_info.nelems;
   mir_value_t nelems = mir_const(g->mu, t_offset, count);

   open_array_t array;
   if (to->dynamic) {
      mir_value_t handle = vlog_new_array(g, &to_info, nelems);
      vlog_open_array(g, &to_info, handle, &array);

      if (nscalars == 1)
         value = vlog_lower_cast(g, to_type, value);

      vlog_store_object(g, array.data, nscalars, value);
      return vlog_trim_queue(g, to, handle);
   }

   vlog_string_op(g, ARRAY_CHECK, vlog_handle_type(g), 2, value, nelems);
   vlog_open_array(g, &from_info, value, &array);

   const vlog_select_t select = { .obj = array.data, .nelems = nscalars };
   return vlog_load_object(g, &select);
}

static vlog_node_t vlog_get_key_dim(const array_type_t *type)
{
   // Dimension of an associative array or NULL for another kind of array
   const bool is_assoc = type->dim != NULL && vlog_is_assoc_dim(type->dim);
   return is_assoc ? type->dim : NULL;
}

static mir_value_t vlog_lower_to_array(vlog_gen_t *g, const array_type_t *to,
                                       vlog_node_t v, bool borrow)
{
   // Evaluate an expression which is assigned to an object with the given
   // type where at least one of them is a dynamic array.  The result with
   // BORROW must only be read and not stored in a variable.

   const array_type_t from = vlog_array_type(v);

   vlog_node_t to_key = vlog_get_key_dim(to);
   vlog_node_t from_key = vlog_get_key_dim(&from);
   if ((to_key != NULL || from_key != NULL)
       && (to_key == NULL || from_key == NULL
           || !vlog_same_keys(to_key, from_key)))
      fatal_at(vlog_loc(v), "the arrays have indexes of different types");

   mir_value_t value;
   if (from.dynamic)
      value = vlog_lower_dynamic(g, v, borrow || !to->dynamic);
   else
      value = vlog_lower_rvalue(g, v);

   array_type_t type = *to;
   if (borrow)
      type.dim = NULL;   // The size is only limited in an assignment

   value = vlog_convert_array(g, v, &type, &from, value);

   if (from.dynamic && !borrow && !to->dynamic) {
      // The elements may be arrays
      array_info_t info;
      vlog_get_array_info(g, from.elem, &info);

      if (info.layout & (ARRAY_HANDLES | ARRAY_EMBEDDED))
         value = vlog_share_value(g, to->shape, value);
   }

   return value;
}

static mir_value_t vlog_lower_as_decl(vlog_gen_t *g, vlog_node_t decl,
                                      vlog_node_t v, const type_info_t *ti)
{
   // Value of an argument, the result of a function or a member

   if (!vlog_is_array_copy(decl, v))
      return vlog_lower_as_object(g, v, ti);

   const array_type_t type = vlog_array_type(decl);
   return vlog_lower_to_array(g, &type, v, false);
}

static mir_value_t vlog_lower_as_array(vlog_gen_t *g, vlog_node_t v,
                                       array_info_t *info)
{
   // Evaluate an array of any kind which is only read

   const array_type_t type = vlog_array_type(v);
   vlog_check_array_type(v, &type);
   vlog_get_array_info(g, type.elem, info);

   if (type.dynamic && type.dim != NULL && vlog_is_assoc_dim(type.dim)) {
      // Copy the elements in the order of the indexes
      info->dim   = type.dim;
      info->assoc = vlog_lower_dynamic(g, v, true);
      return vlog_string_op(g, ASSOC_VALUES, vlog_handle_type(g), 1,
                            info->assoc);
   }
   else if (type.dynamic)
      return vlog_lower_dynamic(g, v, true);

   const array_type_t queue = vlog_queue_of(type.elem);
   return vlog_lower_to_array(g, &queue, v, true);
}

static mir_value_t vlog_lower_dynamic_new(vlog_gen_t *g, vlog_node_t v)
{
   // See 1800-2023 section 7.5.1

   const array_type_t type = vlog_array_type(v);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);

   array_info_t info;
   vlog_get_array_info(g, type.elem, &info);

   mir_value_t size = vlog_lower_rvalue(g, vlog_left(v));
   mir_value_t count = vlog_array_index(g, size);

   vlog_node_t def = vlog_dynamic_default(v);

   mir_value_t init = MIR_NULL_VALUE;
   if (vlog_has_value(v) && def == NULL)
      init = vlog_lower_to_array(g, &type, vlog_value(v), true);

   mir_value_t handle = vlog_new_array(g, &info, count);

   if (def != NULL) {
      mir_value_t value = vlog_lower_element(g, &info, def);

      open_array_t array;
      vlog_open_array(g, &info, handle, &array);

      vlog_each_t each;
      mir_value_t nth = vlog_each_start(g, &each, count);
      mir_value_t ptr = vlog_array_element(g, &info, &array, nth);

      if (info.layout & (ARRAY_HANDLES | ARRAY_EMBEDDED))
         value = vlog_share_value(g, type.elem, value);

      vlog_store_object(g, ptr, info.nelems, value);
      vlog_each_end(g, &each);
      return handle;
   }

   if (!vlog_is_zero_default(g, &info))
      vlog_string_op(g, ARRAY_FILL, t_handle, 3, handle,
                     vlog_lower_default_element(g, &info),
                     mir_const(g->mu, t_offset, 0));

   if (!mir_is_null(init))
      vlog_string_op(g, ARRAY_COPY, t_handle, 2, handle, init);

   return handle;
}

static mir_value_t vlog_merge_dynamic(vlog_gen_t *g, vlog_node_t where,
                                      const array_info_t *info,
                                      mir_value_t left, mir_value_t right)
{
   // Result of the conditional operator if the condition is unknown: see
   // 1800-2023 section 11.4.11

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);

   open_array_t larray, rarray, merged;
   vlog_open_array(g, info, left, &larray);
   vlog_open_array(g, info, right, &rarray);

   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   mir_value_t same =
      mir_build_cmp(g->mu, MIR_CMP_EQ, larray.count, rarray.count);
   mir_value_t count =
      mir_build_select(g->mu, t_offset, same, larray.count, zero);

   mir_value_t handle = vlog_new_array(g, info, count);
   vlog_string_op(g, ARRAY_FILL, t_handle, 3, handle,
                  vlog_lower_default_element(g, info), zero);
   vlog_open_array(g, info, handle, &merged);

   vlog_each_t each;
   mir_value_t i = vlog_each_start(g, &each, count);
   mir_value_t lelem = vlog_array_element(g, info, &larray, i);
   mir_value_t relem = vlog_array_element(g, info, &rarray, i);
   mir_value_t cmp = vlog_compare_elements(g, where, V_BINARY_CASE_EQ, info,
                                           lelem, relem);

   mir_block_t copy_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, vlog_lower_test(g, cmp), copy_bb, next_bb);

   mir_set_cursor(g->mu, copy_bb, MIR_APPEND);
   mir_value_t value = vlog_element_value(g, info, lelem);
   vlog_store_object(g, vlog_array_element(g, info, &merged, i),
                     info->nelems, value);
   mir_build_jump(g->mu, next_bb);

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);
   vlog_each_end(g, &each);

   return handle;
}

static mir_value_t vlog_lower_dynamic_cond(vlog_gen_t *g, vlog_node_t v,
                                           bool borrow)
{
   vlog_node_t left = vlog_left(v), right = vlog_right(v);
   const array_type_t type = vlog_array_type(v);

   mir_value_t var = mir_add_var(g->mu, vlog_handle_type(g), MIR_NULL_STAMP,
                                 ident_uniq("array"), MIR_VAR_TEMP);

   mir_block_t left_bb = mir_add_block(g->mu);
   mir_block_t right_bb = mir_add_block(g->mu);
   mir_block_t exit_bb = mir_add_block(g->mu);

   mir_value_t value = vlog_lower_rvalue(g, vlog_value(v));

   if (mir_is(g->mu, value, MIR_TYPE_VEC4)) {
      mir_type_t t_value = mir_get_type(g->mu, value);
      mir_value_t zero = vlog_lower_zero(g, t_value);
      value = mir_build_binary(g->mu, MIR_VEC_LOG_NEQ, t_value, value, zero);

      mir_block_t known_bb = mir_add_block(g->mu);
      mir_block_t merge_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, mir_build_defined(g->mu, value),
                     known_bb, merge_bb);

      mir_set_cursor(g->mu, merge_bb, MIR_APPEND);

      array_info_t info;
      vlog_get_array_info(g, type.elem, &info);

      if ((info.layout & (ARRAY_HANDLES | ARRAY_EMBEDDED))
          || vlog_assoc_dim(v) != NULL) {
         vlog_check_condition(g, value);
         mir_build_store(g->mu, var, vlog_empty_array(g));
      }
      else {
         mir_value_t larray = vlog_lower_to_array(g, &type, left, true);
         mir_value_t rarray = vlog_lower_to_array(g, &type, right, true);
         mir_build_store(g->mu, var,
                         vlog_merge_dynamic(g, v, &info, larray, rarray));
      }
      mir_build_jump(g->mu, exit_bb);

      mir_set_cursor(g->mu, known_bb, MIR_APPEND);
   }

   mir_build_cond(g->mu, vlog_lower_test(g, value), left_bb, right_bb);

   mir_set_cursor(g->mu, left_bb, MIR_APPEND);
   mir_build_store(g->mu, var, vlog_lower_to_array(g, &type, left, borrow));
   mir_build_jump(g->mu, exit_bb);

   mir_set_cursor(g->mu, right_bb, MIR_APPEND);
   mir_build_store(g->mu, var, vlog_lower_to_array(g, &type, right, borrow));
   mir_build_jump(g->mu, exit_bb);

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
   return mir_build_load(g->mu, var);
}

static mir_value_t vlog_push_element(vlog_gen_t *g, const array_info_t *info,
                                     mir_value_t handle, mir_value_t value,
                                     bool front)
{
   // The array must not be empty or be the result of vlog_ensure_array

   mir_type_t t_offset = mir_offset_type(g->mu);
   return vlog_string_op(g, ARRAY_PUSH, vlog_handle_type(g), 3, handle,
                         vlog_element_pointer(g, info, value),
                         mir_const(g->mu, t_offset, front));
}

static mir_value_t vlog_lower_dynamic_pattern(vlog_gen_t *g, vlog_node_t v,
                                              vlog_shape_t elem)
{
   // Assignment pattern or unpacked array concatenation, see 1800-2023
   // sections 10.9.1 and 10.10

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);

   array_info_t info;
   vlog_get_array_info(g, elem, &info);

   const int nparams = vlog_params(v);
   if (nparams == 0)
      return vlog_empty_array(g);

   bool spread = false;
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      if (!vlog_has_left(item) || vlog_kind(vlog_left(item)) != V_EMPTY)
         fatal_at(vlog_loc(item), "the elements of a dynamic array or queue "
                  "can only be given by position");

      spread |= vlog_is_spread(vlog_type(v), vlog_right(item));
   }

   if (spread) {
      mir_value_t zero = mir_const(g->mu, t_offset, 0);
      mir_value_t handle = vlog_new_array(g, &info, zero);
      const array_type_t queue = vlog_queue_of(elem);

      for (int i = 0; i < nparams; i++) {
         vlog_node_t right = vlog_right(vlog_param(v, i));
         if (vlog_is_spread(vlog_type(v), right)) {
            mir_value_t part = vlog_lower_to_array(g, &queue, right, true);
            handle =
               vlog_string_op(g, ARRAY_APPEND, t_handle, 2, handle, part);
         }
         else {
            mir_value_t value = vlog_lower_element(g, &info, right);
            handle = vlog_push_element(g, &info, handle, value, false);
         }
      }

      return handle;
   }

   mir_value_t count = mir_const(g->mu, t_offset, nparams);
   mir_value_t repeat = MIR_NULL_VALUE;
   if (vlog_has_value(v)) {
      const int64_t cval = vlog_must_be_const(vlog_value(v));
      if (cval <= 0)
         fatal_at(vlog_loc(vlog_value(v)), "replication count of an "
                  "assignment pattern must be positive");

      repeat = mir_const(g->mu, t_offset, cval);
      count = mir_const(g->mu, t_offset, cval * nparams);
   }

   mir_value_t handle = vlog_new_array(g, &info, count);

   open_array_t array;
   vlog_open_array(g, &info, handle, &array);

   for (int i = 0; i < nparams; i++) {
      vlog_node_t right = vlog_right(vlog_param(v, i));
      mir_value_t value = vlog_lower_element(g, &info, right);
      mir_value_t first = mir_const(g->mu, t_offset, i);

      if (mir_is_null(repeat)) {
         mir_value_t ptr = vlog_array_element(g, &info, &array, first);
         vlog_store_object(g, ptr, info.nelems, value);
         continue;
      }

      vlog_each_t each;
      mir_value_t nth = vlog_each_start(g, &each, repeat);
      mir_value_t pos =
         mir_build_add(g->mu, t_offset, first,
                       vlog_scaled_index(g, nth, nparams));
      mir_value_t ptr = vlog_array_element(g, &info, &array, pos);

      if (info.layout & (ARRAY_HANDLES | ARRAY_EMBEDDED))
         value = vlog_share_value(g, elem, value);

      vlog_store_object(g, ptr, info.nelems, value);
      vlog_each_end(g, &each);
   }

   return handle;
}

static mir_value_t vlog_lower_assoc_pattern(vlog_gen_t *g, vlog_node_t v,
                                            const array_type_t *type)
{
   // See 1800-2023 section 7.9.11

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);

   array_info_t info;
   vlog_get_array_info(g, type->elem, &info);

   mir_value_t handle = vlog_empty_array(g);

   const int nparams = vlog_params(v);
   if (nparams == 0)
      return handle;

   handle = vlog_ensure_assoc(g, &info, type->dim, handle);

   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      if (vlog_has_left(item) && vlog_kind(vlog_left(item)) == V_EMPTY)
         fatal_at(vlog_loc(item), "each element in the assignment pattern of "
                  "an associative array must have an index");

      if (vlog_has_left(item)) {
         mir_value_t index = vlog_lower_index(g, type->dim, vlog_left(item));
         mir_value_t value = vlog_lower_element(g, &info, vlog_right(item));
         mir_value_t flags;
         mir_value_t key = vlog_lower_key(g, type->dim, index, 0, &flags);
         handle = vlog_string_op(g, ASSOC_OWN, t_handle, 3, handle, key, flags);

         mir_value_t address =
            vlog_string_op(g, ASSOC_OWNED, t_handle, 1, handle);

         mir_block_t store_bb = mir_add_block(g->mu);
         mir_block_t next_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, mir_build_test(g->mu, address),
                        store_bb, next_bb);

         mir_set_cursor(g->mu, store_bb, MIR_APPEND);
         vlog_store_object(g, vlog_element_address(g, &info, address),
                           info.nelems, value);
         mir_build_jump(g->mu, next_bb);

         mir_set_cursor(g->mu, next_bb, MIR_APPEND);
      }
   }

   // The default is set last as it is the initial value of a new element
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      if (!vlog_has_left(item)) {
         mir_value_t value = vlog_lower_element(g, &info, vlog_right(item));
         vlog_string_op(g, ASSOC_DEFAULT, t_handle, 3, handle,
                        vlog_element_pointer(g, &info, value),
                        mir_const(g->mu, t_offset, 1));
      }
   }

   return handle;
}

static mir_value_t vlog_lower_queue_slice(vlog_gen_t *g, vlog_node_t v)
{
   // See 1800-2023 sections 7.4.6 and 7.10.1

   vlog_node_t value = vlog_value(v);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);

   mir_value_t handle = vlog_lower_dynamic(g, value, true);
   mir_value_t left = vlog_array_index(g, vlog_lower_rvalue(g, vlog_left(v)));

   mir_value_t first = left, last;
   if (vlog_subkind(v) == V_RANGE_CONST)
      last = vlog_array_index(g, vlog_lower_rvalue(g, vlog_right(v)));
   else {
      mir_value_t unknown = mir_const(g->mu, t_offset, ARRAY_UNKNOWN);
      mir_value_t less = mir_const(g->mu, t_offset, vlog_size(v) - 1);
      mir_value_t known = mir_build_cmp(g->mu, MIR_CMP_NEQ, left, unknown);

      last = left;
      if (vlog_subkind(v) == V_RANGE_POS)
         last = mir_build_add(g->mu, t_offset, left, less);
      else
         first = mir_build_sub(g->mu, t_offset, left, less);

      first = mir_build_select(g->mu, t_offset, known, first, unknown);
   }

   mir_value_t result =
      vlog_string_op(g, ARRAY_SLICE, t_handle, 3, handle, first, last);

   vlog_node_t dim = vlog_shape_dim(vlog_shape_of(value), 0);
   if (vlog_subkind(dim) != V_DIM_QUEUE) {
      // The slice of a dynamic array has a fixed size
      mir_value_t size =
         mir_build_add(g->mu, t_offset, mir_const(g->mu, t_offset, 1),
                       mir_build_sub(g->mu, t_offset, last, first));
      vlog_string_op(g, ARRAY_CHECK, t_handle, 2, result, size);
   }

   return result;
}

static mir_value_t vlog_lower_dynamic(vlog_gen_t *g, vlog_node_t v, bool borrow)
{
   // Evaluate an expression whose value is a dynamic array or queue.  The
   // result with BORROW must only be read and not stored in a variable.

   for (int i = 0; i < g->saved.count; i++) {
      if (g->saved.items[i].node == v)
         return g->saved.items[i].value;
   }

   const bool save_write = g->write;
   g->write = false;

   mir_value_t result;
   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
   case V_BIT_SELECT:
   case V_MEMBER_REF:
      {
         const vlog_select_t select = vlog_lower_select(g, v);
         result = vlog_valid_handle(g, &select, vlog_load_handle(g, &select));

         if (!borrow)
            result = vlog_string_op(g, ARRAY_SHARE, vlog_handle_type(g), 1,
                                    result);
      }
      break;
   case V_PART_SELECT:
      result = vlog_lower_queue_slice(g, v);
      break;
   case V_DYNAMIC_NEW:
      result = vlog_lower_dynamic_new(g, v);
      break;
   case V_COND_EXPR:
      result = vlog_lower_dynamic_cond(g, v, borrow);
      break;
   case V_PATTERN_EXPR:
      {
         const array_type_t type = vlog_array_type(v);
         if (type.dim != NULL && vlog_is_assoc_dim(type.dim)) {
            result = vlog_lower_assoc_pattern(g, v, &type);
            break;
         }

         result = vlog_lower_dynamic_pattern(g, v, type.elem);
         result = vlog_trim_queue(g, &type, result);
      }
      break;
   case V_ARRAY_METHOD:
      result = vlog_lower_array_method(g, v);
      break;
   case V_USER_FCALL:
      result = vlog_lower_func_call(g, v);
      break;
   case V_CAST:
      {
         const array_type_t type = vlog_array_type(v);
         result = vlog_lower_to_array(g, &type, vlog_value(v), borrow);
      }
      break;
   case V_OP_ASSIGN:
      vlog_lower_operator_assignment(g, v);
      result = vlog_lower_dynamic(g, vlog_target(v), borrow);
      break;
   default:
      fatal_at(vlog_loc(v), "sorry, this expression cannot be used as a "
               "dynamic array");
   }

   g->write = save_write;
   return result;
}

static vlog_select_t vlog_lower_target(vlog_gen_t *g, vlog_node_t v)
{
   // The elements of a dynamic array must not be shared with another
   // variable when they are changed

   const bool save_write = g->write;
   g->write = true;

   vlog_select_t result = vlog_lower_select(g, v);

   g->write = save_write;
   return result;
}

static bool vlog_has_dynamic_select(vlog_node_t v)
{
   // True if the object is an element of a dynamic array or part of one

   for (;;) {
      switch (vlog_kind(v)) {
      case V_CONCAT:
         {
            const int nparams = vlog_params(v);
            for (int i = 0; i < nparams; i++) {
               if (vlog_has_dynamic_select(vlog_param(v, i)))
                  return true;
            }

            return false;
         }
      case V_BIT_SELECT:
         {
            const vlog_shape_t shape = vlog_shape_of(vlog_value(v));
            if (shape.decl != NULL && vlog_has_dynamic_dims(shape.decl)) {
               const int nunpacked = vlog_shape_unpacked(shape);
               const int nparams = vlog_params(v);
               for (int i = 0; i < nparams && i < nunpacked; i++) {
                  if (vlog_is_dynamic_dim(vlog_shape_dim(shape, i)))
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

static mir_type_t vlog_element_target_type(vlog_gen_t *g, vlog_node_t v)
{
   // Type of an element or part of one without evaluating the indexes

   if (vlog_is_string(v))
      return mir_vstring_type(g->mu);
   else if (vlog_is_real_element(v))
      return vlog_is_short_type(v)
         ? vlog_shortreal_type(g) : mir_double_type(g->mu);
   else if (vlog_is_twostate(g, v))
      return vlog_twostate_type(g, vlog_width(v), false);
   else
      return mir_vec4_type(g->mu, vlog_width(v), false);
}

static void vlog_store_dynamic(vlog_gen_t *g, vlog_node_t target,
                               mir_value_t handle)
{
   const vlog_select_t select = vlog_lower_target(g, target);
   mir_value_t old = vlog_load_handle(g, &select);
   vlog_store_handle(g, &select, old, vlog_replace_array(g, old, handle));
}

static bool vlog_same_variable(vlog_node_t a, vlog_node_t b)
{
   if (vlog_kind(a) != vlog_kind(b))
      return false;

   switch (vlog_kind(a)) {
   case V_REF:
      return vlog_has_ref(a) && vlog_has_ref(b) && vlog_ref(a) == vlog_ref(b);
   case V_MEMBER_REF:
      return vlog_ref(a) == vlog_ref(b)
         && vlog_same_variable(vlog_value(a), vlog_value(b));
   default:
      return false;
   }
}

static bool vlog_lower_append(vlog_gen_t *g, vlog_node_t target,
                              vlog_node_t rhs)
{
   // The assignments "q = {q, x}" and "q = {x, q}" take a constant time

   if (vlog_kind(rhs) != V_PATTERN_EXPR || vlog_has_value(rhs)
       || vlog_assoc_dim(target) != NULL)
      return false;

   const int nparams = vlog_params(rhs);
   if (nparams < 2)
      return false;

   const bool at_front =
      !vlog_same_variable(target, vlog_right(vlog_param(rhs, 0)));
   const int nth = at_front ? nparams - 1 : 0;
   if (!vlog_same_variable(target, vlog_right(vlog_param(rhs, nth))))
      return false;

   vlog_node_t rhs_type = vlog_type(rhs);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t right = vlog_right(vlog_param(rhs, i));
      if (i == nth)
         continue;
      else if (vlog_is_spread(rhs_type, right) || vlog_has_side_effects(right))
         return false;
   }

   const array_type_t type = vlog_array_type(target);

   array_info_t info;
   vlog_get_array_info(g, type.elem, &info);

   mir_value_t *values LOCAL = xmalloc_array(nparams, sizeof(mir_value_t));
   for (int i = 0; i < nparams; i++) {
      if (i != nth)
         values[i] =
            vlog_lower_element(g, &info, vlog_right(vlog_param(rhs, i)));
   }

   const vlog_select_t select = vlog_lower_target(g, target);
   mir_value_t old = vlog_load_handle(g, &select);
   mir_value_t handle = vlog_ensure_array(g, &info, old);

   for (int i = 0; i < nparams - 1; i++) {
      mir_value_t value = values[at_front ? nparams - 2 - i : i + 1];
      handle = vlog_push_element(g, &info, handle, value, at_front);
   }

   vlog_store_handle(g, &select, old, vlog_trim_queue(g, &type, handle));
   return true;
}

static void vlog_copy_out(vlog_gen_t *g, vlog_node_t port, vlog_node_t arg,
                          mir_value_t value)
{
   // Assign the value of an output argument to the actual

   if (vlog_is_array_copy(port, arg)) {
      const array_type_t to = vlog_array_type(arg);
      const array_type_t from = vlog_array_type(port);
      value = vlog_convert_array(g, arg, &to, &from, value);
   }

   vlog_assign_variable(g, arg, value, NULL);
}

static mir_value_t vlog_compare_elements(vlog_gen_t *g, vlog_node_t where,
                                         vlog_binary_t op,
                                         const array_info_t *info,
                                         mir_value_t left, mir_value_t right)
{
   // Compare two elements in memory, the result is a one bit vector

   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);

   if (info->leaf != NULL && vlog_has_handles(info->leaf))
      fatal_at(vlog_loc(where), "sorry, structures which have a dynamic array "
               "or a queue as a member cannot be compared");

   if (info->leaf != NULL && mir_is_null(info->ti->real)) {
      mir_value_t lvalue = vlog_element_value(g, info, left);
      mir_value_t rvalue = vlog_element_value(g, info, right);

      mir_value_t cmp;
      if (mir_is_string(g->mu, info->ti->type))
         cmp = vlog_compare_strings(g, op, lvalue, rvalue);
      else if (mir_is_vector(g->mu, lvalue))
         cmp = vlog_lower_vector_binary(g, op, lvalue, rvalue, MIR_NULL_TYPE);
      else
         cmp = mir_build_cmp(g->mu, MIR_CMP_EQ, lvalue, rvalue);

      return mir_build_cast(g->mu, t_logic, cmp);
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   vlog_shape_t elem = info->elem;
   vlog_node_t dim = NULL;
   mir_value_t result = MIR_NULL_VALUE;

   if (info->leaf == NULL) {
      while (!vlog_is_dynamic_dim((dim = vlog_shape_dim(elem, 0))))
         elem = vlog_shape_elem(elem);

      elem = vlog_shape_elem(elem);
   }

   for (unsigned i = 0; i < info->nelems; i++) {
      mir_value_t pos = mir_const(g->mu, t_offset, i);
      mir_value_t lvalue =
         mir_build_load(g->mu, mir_build_array_ref(g->mu, left, pos));
      mir_value_t rvalue =
         mir_build_load(g->mu, mir_build_array_ref(g->mu, right, pos));

      mir_value_t cmp;
      if (info->leaf == NULL)
         cmp = vlog_compare_arrays(g, where, op, dim, elem, lvalue, rvalue);
      else {
         lvalue = vlog_bits_to_real(g, lvalue);
         rvalue = vlog_bits_to_real(g, rvalue);
         cmp = mir_build_cast(g->mu, t_logic,
                              mir_build_cmp(g->mu, MIR_CMP_EQ, lvalue, rvalue));
      }

      if (mir_is_null(result))
         result = cmp;
      else
         result = mir_build_binary(g->mu, MIR_VEC_LOG_AND, t_logic,
                                   result, cmp);
   }

   return result;
}

static mir_value_t vlog_compare_arrays(vlog_gen_t *g, vlog_node_t where,
                                       vlog_binary_t op, vlog_node_t dim,
                                       vlog_shape_t elem, mir_value_t left,
                                       mir_value_t right)
{
   // Arrays with different sizes are never equal, otherwise the result is
   // the same as for arrays with a fixed size

   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
   mir_value_t var = mir_add_var(g->mu, t_logic, MIR_NULL_STAMP,
                                 ident_uniq("equal"), MIR_VAR_TEMP);

   array_info_t info;
   vlog_get_array_info(g, elem, &info);

   mir_value_t same_keys = MIR_NULL_VALUE;
   if (dim != NULL && vlog_is_assoc_dim(dim)) {
      mir_type_t t_offset = mir_offset_type(g->mu);
      mir_type_t t_handle = vlog_handle_type(g);

      same_keys = mir_build_cmp(g->mu, MIR_CMP_NEQ,
                                vlog_string_op(g, ASSOC_SAME_KEYS, t_offset, 2,
                                               left, right),
                                mir_const(g->mu, t_offset, 0));
      left = vlog_string_op(g, ASSOC_VALUES, t_handle, 1, left);
      right = vlog_string_op(g, ASSOC_VALUES, t_handle, 1, right);
   }

   open_array_t larray, rarray;
   vlog_open_array(g, &info, left, &larray);
   vlog_open_array(g, &info, right, &rarray);

   mir_value_t same =
      mir_build_cmp(g->mu, MIR_CMP_EQ, larray.count, rarray.count);
   if (!mir_is_null(same_keys))
      same = mir_build_and(g->mu, same, same_keys);

   mir_build_store(g->mu, var, mir_build_cast(g->mu, t_logic, same));

   mir_block_t same_bb = mir_add_block(g->mu);
   mir_block_t exit_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, same, same_bb, exit_bb);

   mir_set_cursor(g->mu, same_bb, MIR_APPEND);

   vlog_each_t each;
   mir_value_t i = vlog_each_start(g, &each, larray.count);
   mir_value_t cmp =
      vlog_compare_elements(g, where, op, &info,
                            vlog_array_element(g, &info, &larray, i),
                            vlog_array_element(g, &info, &rarray, i));
   mir_value_t all =
      mir_build_binary(g->mu, MIR_VEC_LOG_AND, t_logic,
                       mir_build_load(g->mu, var), cmp);
   mir_build_store(g->mu, var, all);
   vlog_each_end(g, &each);

   mir_build_jump(g->mu, exit_bb);

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
   return mir_build_load(g->mu, var);
}

static mir_value_t vlog_int_value(vlog_gen_t *g, mir_value_t value)
{
   mir_type_t t_int = mir_int_type(g->mu, INT32_MIN, INT32_MAX);
   return mir_build_cast(g->mu, mir_vec2_type(g->mu, 32, true),
                         mir_build_cast(g->mu, t_int, value));
}

static void vlog_set_iterators(vlog_gen_t *g, vlog_node_t v,
                               const array_info_t *info, mir_value_t ptr,
                               mir_value_t index)
{
   // Assign the variables for the element and its index before evaluating
   // the expression in a with clause

   vlog_node_t item = vlog_decl(v, 0);
   const type_info_t *ti = vlog_decl_info(g, item);
   const unsigned nelems = vlog_size(item);
   mir_value_t var = vlog_add_local(g, item, ti, nelems, 0);
   vlog_store_object(g, var, nelems, vlog_element_value(g, info, ptr));

   vlog_node_t pos = vlog_decl(v, 1);
   mir_value_t pos_var = vlog_add_local(g, pos, vlog_decl_info(g, pos), 1, 0);

   if (mir_is_null(info->keys)) {
      mir_build_store(g->mu, pos_var, vlog_int_value(g, index));
      return;
   }

   const vlog_shape_t key = { .decl = vlog_type(info->dim) };

   array_info_t kinfo;
   vlog_get_array_info(g, key, &kinfo);

   open_array_t keys;
   vlog_open_array(g, &kinfo, info->keys, &keys);

   mir_value_t kptr = vlog_array_element(g, &kinfo, &keys, index);
   mir_build_store(g->mu, pos_var, vlog_element_value(g, &kinfo, kptr));
}

static bool vlog_is_index_method(vlog_method_t method)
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

static void vlog_load_keys(vlog_gen_t *g, vlog_node_t v, array_info_t *info)
{
   // The method may need the indexes of an associative array

   if (info->dim == NULL || !vlog_has_type(info->dim)
       || (!vlog_has_left(v) && !vlog_is_index_method(vlog_subkind(v))))
      return;

   const vlog_shape_t key = { .decl = vlog_type(info->dim) };

   array_info_t kinfo;
   vlog_get_array_info(g, key, &kinfo);

   mir_type_t t_offset = mir_offset_type(g->mu);
   info->keys = vlog_string_op(g, ASSOC_KEYS, vlog_handle_type(g), 2,
                               info->assoc,
                               mir_const(g->mu, t_offset, kinfo.layout));
}

static mir_type_t vlog_method_type(vlog_gen_t *g, vlog_node_t v,
                                   const array_info_t *info)
{
   // Type of the values which are compared or added by a method

   if (!vlog_has_left(v))
      return info->ti->type;

   vlog_node_t with = vlog_left(v);
   if (vlog_is_string(with))
      return mir_vstring_type(g->mu);
   else if (vlog_is_real(with))
      return mir_double_type(g->mu);
   else if (vlog_is_twostate(g, with))
      return vlog_twostate_type(g, vlog_width(with), vlog_is_signed(with));
   else
      return mir_vec4_type(g->mu, vlog_width(with), vlog_is_signed(with));
}

static mir_value_t vlog_method_value(vlog_gen_t *g, vlog_node_t v,
                                     const array_info_t *info, mir_type_t type,
                                     mir_value_t ptr, mir_value_t index)
{
   if (!vlog_has_left(v))
      return vlog_element_value(g, info, ptr);

   vlog_set_iterators(g, v, info, ptr, index);
   return vlog_lower_as_type(g, vlog_left(v), type);
}

static mir_value_t vlog_lower_reduction(vlog_gen_t *g, vlog_node_t v)
{
   // See 1800-2023 section 7.12.3

   array_info_t info;
   mir_value_t handle = vlog_lower_as_array(g, vlog_value(v), &info);
   vlog_load_keys(g, v, &info);

   mir_type_t type = vlog_method_type(g, v, &info);

   mir_value_t var = mir_add_var(g->mu, type, MIR_NULL_STAMP,
                                 ident_uniq("result"), MIR_VAR_TEMP);

   const vlog_method_t method = vlog_subkind(v);
   const bool is_real = mir_get_class(g->mu, type) == MIR_TYPE_REAL;

   mir_value_t first;
   if (is_real)
      first = mir_const_real(g->mu, type,
                             method == V_METHOD_ARRAY_PRODUCT ? 1.0 : 0.0);
   else {
      mir_type_t t_bit = mir_vec2_type(g->mu, 1, true);
      switch (method) {
      case V_METHOD_ARRAY_PRODUCT:
         t_bit = mir_vec2_type(g->mu, 1, false);
         // Fall-through
      case V_METHOD_ARRAY_AND:
         first = mir_build_cast(g->mu, type,
                                mir_const_vec(g->mu, t_bit, 1, 0));
         break;
      default:
         first = vlog_lower_zero(g, type);
         break;
      }
   }

   mir_build_store(g->mu, var, first);

   open_array_t array;
   vlog_open_array(g, &info, handle, &array);

   vlog_each_t each;
   mir_value_t i = vlog_each_start(g, &each, array.count);
   mir_value_t ptr = vlog_array_element(g, &info, &array, i);
   mir_value_t value = vlog_method_value(g, v, &info, type, ptr, i);
   mir_value_t cur = mir_build_load(g->mu, var), next;

   if (is_real && method == V_METHOD_ARRAY_PRODUCT)
      next = mir_build_mul(g->mu, type, cur, value);
   else if (is_real)
      next = mir_build_add(g->mu, type, cur, value);
   else {
      mir_vec_op_t op;
      switch (method) {
      case V_METHOD_ARRAY_SUM:     op = MIR_VEC_ADD; break;
      case V_METHOD_ARRAY_PRODUCT: op = MIR_VEC_MUL; break;
      case V_METHOD_ARRAY_AND:     op = MIR_VEC_BIT_AND; break;
      case V_METHOD_ARRAY_OR:      op = MIR_VEC_BIT_OR; break;
      case V_METHOD_ARRAY_XOR:     op = MIR_VEC_BIT_XOR; break;
      default:                     CANNOT_HANDLE(v);
      }

      next = mir_build_binary(g->mu, op, type, cur, value);
   }

   mir_build_store(g->mu, var, next);
   vlog_each_end(g, &each);

   return mir_build_load(g->mu, var);
}

static mir_value_t vlog_lower_method_keys(vlog_gen_t *g, vlog_node_t v,
                                          const array_info_t *info,
                                          mir_value_t handle, int64_t *flags)
{
   // Array with the values which are compared and how to compare them

   mir_type_t type = vlog_method_type(g, v, info);
   int kind, width = 0;
   if (mir_get_class(g->mu, type) == MIR_TYPE_REAL)
      kind = ARRAY_KEY_REAL;
   else if (mir_is_string(g->mu, type))
      kind = ARRAY_KEY_STRING;
   else {
      kind = mir_get_signed(g->mu, type) ? ARRAY_KEY_SIGNED
         : ARRAY_KEY_UNSIGNED;
      width = mir_get_size(g->mu, type);
   }

   *flags = ARRAY_ORDER_FLAGS(0, kind, width);

   if (!vlog_has_left(v))
      return handle;

   mir_type_t t_offset = mir_offset_type(g->mu);
   const bool four_state = mir_get_class(g->mu, type) == MIR_TYPE_VEC4;
   const int64_t layout =
      ARRAY_LAYOUT(1, four_state ? ARRAY_FOUR_STATE : 0);

   open_array_t array;
   vlog_open_array(g, info, handle, &array);

   mir_value_t keys = vlog_string_op(g, ARRAY_NEW, vlog_handle_type(g), 3,
                                     array.count,
                                     mir_const(g->mu, t_offset, layout),
                                     mir_const(g->mu, t_offset, 0));

   const type_info_t kti = { .type = type };
   const array_info_t kinfo = { .ti = &kti, .nelems = 1 };

   open_array_t karray;
   vlog_open_array(g, &kinfo, keys, &karray);

   vlog_each_t each;
   mir_value_t i = vlog_each_start(g, &each, array.count);
   mir_value_t ptr = vlog_array_element(g, info, &array, i);
   mir_value_t value = vlog_method_value(g, v, info, type, ptr, i);
   mir_build_store(g->mu, vlog_array_element(g, &kinfo, &karray, i), value);
   vlog_each_end(g, &each);

   return keys;
}

static mir_value_t vlog_lower_find(vlog_gen_t *g, vlog_node_t v,
                                   const array_info_t *info,
                                   mir_value_t handle)
{
   // Array with the positions of the elements for which the expression in
   // the with clause is true

   bool only_first = false, reverse = false;
   switch (vlog_subkind(v)) {
   case V_METHOD_ARRAY_FIND_LAST:
   case V_METHOD_ARRAY_FIND_LAST_INDEX:
      reverse = true;
      // Fall-through
   case V_METHOD_ARRAY_FIND_FIRST:
   case V_METHOD_ARRAY_FIND_FIRST_INDEX:
      only_first = true;
      break;
   default:
      break;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);

   mir_value_t list =
      vlog_string_op(g, ARRAY_NEW, t_handle, 3, zero,
                     mir_const(g->mu, t_offset, ARRAY_LAYOUT(1, 0)), zero);

   open_array_t array;
   vlog_open_array(g, info, handle, &array);

   mir_value_t tmp = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP,
                                 ident_uniq("index"), MIR_VAR_TEMP);

   vlog_each_t each;
   mir_value_t i = vlog_each_start(g, &each, array.count);

   mir_value_t pos = i;
   if (reverse) {
      mir_value_t one = mir_const(g->mu, t_offset, 1);
      pos = mir_build_sub(g->mu, t_offset, array.count,
                          mir_build_add(g->mu, t_offset, i, one));
   }

   vlog_set_iterators(g, v, info, vlog_array_element(g, info, &array, pos),
                      pos);

   mir_value_t test = vlog_lower_test(g, vlog_lower_rvalue(g, vlog_left(v)));

   mir_block_t match_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, test, match_bb, next_bb);

   mir_set_cursor(g->mu, match_bb, MIR_APPEND);
   mir_build_store(g->mu, tmp, pos);
   vlog_string_op(g, ARRAY_PUSH, t_handle, 3, list, tmp, zero);
   mir_build_jump(g->mu, only_first ? each.exit_bb : next_bb);

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);
   vlog_each_end(g, &each);

   return list;
}

static mir_value_t vlog_lower_order(vlog_gen_t *g, vlog_node_t v,
                                    const array_info_t *info,
                                    mir_value_t handle)
{
   // Array with the positions of the elements in some order

   array_order_t order;
   switch (vlog_subkind(v)) {
   case V_METHOD_ARRAY_MIN:          order = ARRAY_MIN; break;
   case V_METHOD_ARRAY_MAX:          order = ARRAY_MAX; break;
   case V_METHOD_ARRAY_UNIQUE:
   case V_METHOD_ARRAY_UNIQUE_INDEX: order = ARRAY_UNIQUE; break;
   case V_METHOD_ARRAY_REVERSE:      order = ARRAY_REVERSE; break;
   case V_METHOD_ARRAY_SHUFFLE:      order = ARRAY_SHUFFLE; break;
   case V_METHOD_ARRAY_SORT:         order = ARRAY_SORT; break;
   case V_METHOD_ARRAY_RSORT:        order = ARRAY_RSORT; break;
   default:                          CANNOT_HANDLE(v);
   }

   int64_t flags = 0;
   mir_value_t keys = handle;
   if (order != ARRAY_REVERSE && order != ARRAY_SHUFFLE)
      keys = vlog_lower_method_keys(g, v, info, handle, &flags);

   return vlog_string_op(g, ARRAY_ORDER, vlog_handle_type(g), 2, keys,
                         mir_const(g->mu, mir_offset_type(g->mu),
                                   flags | ARRAY_ORDER_FLAGS(order, 0, 0)));
}

static void vlog_lower_reorder(vlog_gen_t *g, vlog_node_t v)
{
   // Ordering methods, see 1800-2023 section 7.12.2

   vlog_node_t value = vlog_value(v);
   const int nsaved = g->saved.count;
   vlog_save_indexes(g, value);

   array_info_t info;
   mir_value_t handle = vlog_lower_as_array(g, value, &info);
   mir_value_t order = vlog_lower_order(g, v, &info, handle);
   mir_value_t result = vlog_string_op(g, ARRAY_PICK, vlog_handle_type(g), 2,
                                       handle, order);

   const bool save_alloc = g->no_alloc;
   g->no_alloc = true;

   if (vlog_is_dynamic(value))
      vlog_store_dynamic(g, value, result);
   else {
      const array_type_t type = vlog_array_type(value);
      const array_type_t queue = vlog_queue_of(info.elem);
      result = vlog_convert_array(g, v, &type, &queue, result);
      vlog_assign_variable(g, value, result, NULL);
   }

   g->no_alloc = save_alloc;

   ATRIM(g->saved, nsaved);
}

static mir_value_t vlog_lower_array_update(vlog_gen_t *g, vlog_node_t v)
{
   // Methods which change the array, see 1800-2023 sections 7.5.3 and
   // 7.10.2.  Returns the value of a removed element.

   vlog_node_t value = vlog_value(v);
   const vlog_method_t method = vlog_subkind(v);

   switch (method) {
   case V_METHOD_ARRAY_REVERSE:
   case V_METHOD_ARRAY_SHUFFLE:
   case V_METHOD_ARRAY_SORT:
   case V_METHOD_ARRAY_RSORT:
      vlog_lower_reorder(g, v);
      return MIR_NULL_VALUE;
   default:
      break;
   }

   const array_type_t type = vlog_array_type(value);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_handle = vlog_handle_type(g);

   array_info_t info;
   vlog_get_array_info(g, type.elem, &info);

   mir_value_t index = MIR_NULL_VALUE;
   if (method == V_METHOD_ASSOC_DELETE)
      index = vlog_lower_index(g, type.dim, vlog_param(v, 0));
   else if (method == V_METHOD_ARRAY_INSERT || method == V_METHOD_ARRAY_REMOVE)
      index = vlog_array_index(g, vlog_lower_rvalue(g, vlog_param(v, 0)));

   mir_value_t elem = MIR_NULL_VALUE;
   switch (method) {
   case V_METHOD_ARRAY_PUSH_BACK:
   case V_METHOD_ARRAY_PUSH_FRONT:
      elem = vlog_lower_element(g, &info, vlog_param(v, 0));
      break;
   case V_METHOD_ARRAY_INSERT:
      elem = vlog_lower_element(g, &info, vlog_param(v, 1));
      break;
   default:
      break;
   }

   const bool save_alloc = g->no_alloc;
   switch (method) {
   case V_METHOD_ARRAY_PUSH_BACK:
   case V_METHOD_ARRAY_PUSH_FRONT:
   case V_METHOD_ARRAY_INSERT:
      break;
   default:
      g->no_alloc = true;   // Nothing to remove if there is no element
      break;
   }

   const vlog_select_t select = vlog_lower_target(g, value);
   mir_value_t old = vlog_load_handle(g, &select), new;
   mir_value_t handle = vlog_valid_handle(g, &select, old);
   mir_value_t result = MIR_NULL_VALUE;

   g->no_alloc = save_alloc;

   switch (method) {
   case V_METHOD_ARRAY_DELETE:
      if (type.dim != NULL && vlog_is_assoc_dim(type.dim))
         new = vlog_string_op(g, ASSOC_CLEAR, t_handle, 1, handle);
      else
         new = vlog_replace_array(g, handle, vlog_empty_array(g));
      break;
   case V_METHOD_ASSOC_DELETE:
      {
         mir_value_t flags;
         mir_value_t key = vlog_lower_key(g, type.dim, index, 0, &flags);
         new = vlog_string_op(g, ASSOC_REMOVE, t_handle, 3, handle, key, flags);
      }
      break;
   case V_METHOD_ARRAY_PUSH_BACK:
   case V_METHOD_ARRAY_PUSH_FRONT:
      new = vlog_ensure_array(g, &info, handle);
      new = vlog_push_element(g, &info, new, elem,
                              method == V_METHOD_ARRAY_PUSH_FRONT);
      new = vlog_trim_queue(g, &type, new);
      break;
   case V_METHOD_ARRAY_INSERT:
      new = vlog_ensure_array(g, &info, handle);
      new = vlog_string_op(g, ARRAY_INSERT, t_handle, 3, new, index,
                           vlog_element_pointer(g, &info, elem));
      new = vlog_trim_queue(g, &type, new);
      break;
   case V_METHOD_ARRAY_REMOVE:
      new = vlog_string_op(g, ARRAY_REMOVE, t_handle, 2, handle, index);
      break;
   case V_METHOD_ARRAY_POP_BACK:
   case V_METHOD_ARRAY_POP_FRONT:
      {
         const bool front = method == V_METHOD_ARRAY_POP_FRONT;
         mir_value_t ptr = vlog_lower_default_element(g, &info);
         new = vlog_string_op(g, ARRAY_POP, t_handle, 3, handle, ptr,
                              mir_const(g->mu, t_offset, front));
         result = vlog_element_value(g, &info, ptr);
      }
      break;
   default:
      CANNOT_HANDLE(v);
   }

   vlog_store_handle(g, &select, old, new);
   return result;
}

static mir_value_t vlog_lower_assoc_method(vlog_gen_t *g, vlog_node_t v)
{
   // See 1800-2023 sections 7.9.3 to 7.9.8

   vlog_node_t value = vlog_value(v), arg = vlog_param(v, 0);
   vlog_node_t dim = vlog_assoc_dim(value);
   mir_type_t t_offset = mir_offset_type(g->mu);

   if (vlog_subkind(v) == V_METHOD_ASSOC_EXISTS) {
      mir_value_t index = vlog_lower_index(g, dim, arg), flags;
      mir_value_t handle = vlog_lower_dynamic(g, value, true);
      mir_value_t key = vlog_lower_key(g, dim, index, 0, &flags);
      return vlog_int_value(g, vlog_string_op(g, ASSOC_EXISTS, t_offset, 3,
                                              handle, key, flags));
   }

   const int nsaved = g->saved.count;
   vlog_save_indexes(g, arg);

   assoc_dir_t dir;
   mir_value_t index = MIR_NULL_VALUE;
   switch (vlog_subkind(v)) {
   case V_METHOD_ASSOC_FIRST: dir = ASSOC_FIRST_KEY; break;
   case V_METHOD_ASSOC_LAST:  dir = ASSOC_LAST_KEY; break;
   case V_METHOD_ASSOC_NEXT:  dir = ASSOC_NEXT_KEY; break;
   case V_METHOD_ASSOC_PREV:  dir = ASSOC_PREV_KEY; break;
   default: CANNOT_HANDLE(v);
   }

   if (dir == ASSOC_NEXT_KEY || dir == ASSOC_PREV_KEY)
      index = vlog_lower_rvalue(g, arg);

   mir_type_t t_int = mir_vec2_type(g->mu, 32, true);
   mir_value_t var = mir_add_var(g->mu, t_int, MIR_NULL_STAMP,
                                 ident_uniq("status"), MIR_VAR_TEMP);
   mir_build_store(g->mu, var, mir_const_vec(g->mu, t_int, 0, 0));

   mir_value_t handle = vlog_lower_dynamic(g, value, true), key;
   mir_value_t found = vlog_step_key(g, dim, handle, dir, index, &key);

   mir_block_t found_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, found, found_bb, merge_bb);

   mir_set_cursor(g->mu, found_bb, MIR_APPEND);

   vlog_assign_variable(g, arg, key, NULL);

   // The result is negative if the variable is too small for the index
   const bool truncated = !vlog_is_string(arg)
      && vlog_width(arg) < vlog_size(vlog_type(dim));
   mir_build_store(g->mu, var,
                   mir_const_vec(g->mu, t_int, truncated ? -1 : 1, 0));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);

   ATRIM(g->saved, nsaved);
   return mir_build_load(g->mu, var);
}

static mir_value_t vlog_lower_array_method(vlog_gen_t *g, vlog_node_t v)
{
   // See 1800-2023 section 7.12

   if (vlog_is_array_update(v))
      return vlog_lower_array_update(g, v);

   const vlog_method_t method = vlog_subkind(v);

   switch (method) {
   case V_METHOD_ARRAY_SUM:
   case V_METHOD_ARRAY_PRODUCT:
   case V_METHOD_ARRAY_AND:
   case V_METHOD_ARRAY_OR:
   case V_METHOD_ARRAY_XOR:
      return vlog_lower_reduction(g, v);
   case V_METHOD_ASSOC_EXISTS:
   case V_METHOD_ASSOC_FIRST:
   case V_METHOD_ASSOC_LAST:
   case V_METHOD_ASSOC_NEXT:
   case V_METHOD_ASSOC_PREV:
      return vlog_lower_assoc_method(g, v);
   default:
      break;
   }

   array_info_t info;
   mir_value_t handle = vlog_lower_as_array(g, vlog_value(v), &info), list;
   vlog_load_keys(g, v, &info);

   switch (method) {
   case V_METHOD_ARRAY_FIND_INDEX:
   case V_METHOD_ARRAY_FIND_FIRST_INDEX:
   case V_METHOD_ARRAY_FIND_LAST_INDEX:
      list = vlog_lower_find(g, v, &info, handle);
      if (mir_is_null(info.keys))
         return list;

      handle = info.keys;
      break;
   case V_METHOD_ARRAY_FIND:
   case V_METHOD_ARRAY_FIND_FIRST:
   case V_METHOD_ARRAY_FIND_LAST:
      list = vlog_lower_find(g, v, &info, handle);
      break;
   case V_METHOD_ARRAY_UNIQUE_INDEX:
      list = vlog_lower_order(g, v, &info, handle);
      if (mir_is_null(info.keys))
         return list;

      handle = info.keys;
      break;
   default:
      list = vlog_lower_order(g, v, &info, handle);
      break;
   }

   return vlog_string_op(g, ARRAY_PICK, vlog_handle_type(g), 2, handle, list);
}

static bool vlog_is_whole_store(vlog_gen_t *g, const vlog_select_t *lvalue,
                                mir_type_t type)
{
   // True if all the bits of one element of an array are assigned

   int64_t offset;
   return lvalue->nelems == 1
      && mir_get_const(g->mu, lvalue->dst_offset, &offset) && offset == 0
      && mir_is(g->mu, lvalue->obj, MIR_TYPE_POINTER)
      && mir_equals(mir_get_elem(g->mu, mir_get_type(g->mu, lvalue->obj)),
                    type);
}

static vlog_node_t vlog_leaf_type(vlog_node_t v)
{
   // The type of a value or of the elements of an array without the
   // dimensions or NULL.  This never makes new nodes.

   while (v != NULL) {
      switch (vlog_kind(v)) {
      case V_VIRTUAL_TYPE:
      case V_CLASS_DECL:
         return v;
      case V_REF:
      case V_HIER_REF:
      case V_MEMBER_REF:
      case V_USER_FCALL:
         v = vlog_has_ref(v) ? vlog_ref(v) : NULL;
         break;
      case V_BIT_SELECT:
      case V_PART_SELECT:
         v = vlog_value(v);
         break;
      case V_COND_EXPR:
         v = vlog_leaf_type(vlog_left(v)) ?: vlog_right(v);
         break;
      case V_DATA_TYPE:
         if (!vlog_has_type(v))
            return v;
         v = vlog_type(v);
         break;
      case V_VAR_DECL:
      case V_LOCAL_DECL:
      case V_TF_PORT_DECL:
      case V_FUNC_DECL:
      case V_TYPE_DECL:
      case V_CLASS_NEW:
      case V_ARRAY_METHOD:
      case V_NULL:
         v = vlog_has_type(v) ? vlog_type(v) : NULL;
         break;
      default:
         return NULL;
      }
   }

   return NULL;
}

static bool vlog_is_handle(vlog_node_t v)
{
   // True if the value is the address of an object

   switch (vlog_kind(v)) {
   case V_NULL:
      return true;
   case V_COND_EXPR:
      return vlog_is_handle(vlog_left(v)) && vlog_is_handle(vlog_right(v));
   default:
      break;
   }

   vlog_node_t type = vlog_leaf_type(v);
   if (type == NULL)
      return false;
   else if (vlog_kind(type) != V_DATA_TYPE)
      return true;

   switch (vlog_subkind(type)) {
   case DT_CHANDLE:
   case DT_MAILBOX:
   case DT_SEMAPHORE:
   case DT_PROCESS:
      return true;
   default:
      return false;
   }
}

static void vlog_check_virtual_value(vlog_node_t target, vlog_node_t value)
{
   // The values of the parameters of an interface may not have been known
   // when this was analysed

   vlog_node_t ttype = vlog_leaf_type(target);
   if (!vlog_is_virtual_type(ttype))
      return;

   vlog_node_t vtype = vlog_leaf_type(value);
   if (!vlog_is_virtual_type(vtype))
      return;

   vlog_node_t param = NULL;
   if (!vlog_same_interface(ttype, vtype, &param))
      fatal_at(vlog_loc(value), "value is not compatible with the target as "
               "parameter %pQ of interface %pQ is different",
               vlog_ident(param), vlog_ident2(vlog_ref(ttype)));
}

static void vlog_assign_parts(vlog_gen_t *g, vlog_node_t target,
                              mir_value_t value)
{
   // Each operand of the concatenation is assigned separately as this may
   // change the size of a queue

   mir_type_t t_offset = mir_offset_type(g->mu);
   value = vlog_lower_cast(g, mir_vec4_type(g->mu, vlog_width(target), false),
                           value);

   const int nparams = vlog_params(target);
   for (int i = 0, pos = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(target, i);
      const unsigned size = vlog_width(p);
      mir_type_t t_part = mir_vec4_type(g->mu, size, false);
      mir_value_t part = mir_build_extract(g->mu, t_part, value,
                                           mir_const(g->mu, t_offset, pos));
      vlog_assign_variable(g, p, part, NULL);
      pos += size;
   }
}

static mir_value_t vlog_assign_variable(vlog_gen_t *g, vlog_node_t target,
                                        mir_value_t value, vlog_node_t rhs)
{
   if (rhs != NULL)
      vlog_check_virtual_value(target, rhs);

   // Returns the value after conversion to the type of the target

   if (mir_is_null(value) && vlog_is_array_copy(target, rhs)) {
      if (vlog_is_dynamic(target) && vlog_lower_append(g, target, rhs))
         return MIR_NULL_VALUE;

      const array_type_t type = vlog_array_type(target);
      value = vlog_lower_to_array(g, &type, rhs, false);
   }

   if (vlog_is_dynamic(target)) {
      vlog_store_dynamic(g, target, value);
      return value;
   }
   else if (vlog_has_dynamic_select(target)) {
      if (mir_is_null(value)) {
         // The expression may change the size of the array
         vlog_check_array_size(target, rhs);
         mir_type_t type = vlog_element_target_type(g, target);
         mir_type_t context = vlog_assign_context(g, type, rhs);
         value = vlog_lower_with_context(g, rhs, context);
      }

      if (vlog_kind(target) == V_CONCAT) {
         vlog_assign_parts(g, target, value);
         return value;
      }
   }

   unsigned nlvalues = 1, targetsz = 0;
   mir_type_t type;
   vlog_select_t lvalue1, *lvalues = &lvalue1;
   vlog_node_t node1, *nodes = &node1;
   if (vlog_kind(target) == V_CONCAT) {
      nlvalues = vlog_count_lvalues(target);
      lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));
      nodes = xmalloc_array(nlvalues, sizeof(vlog_node_t));

      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, nodes, &index);
      assert(index == nlvalues);

      for (int i = 0; i < nlvalues; i++)
         targetsz += lvalues[i].size;

      type = mir_vec4_type(g->mu, targetsz, false);
   }
   else {
      lvalue1 = vlog_lower_target(g, target);
      node1 = target;
      targetsz = lvalue1.size;
      type = vlog_target_type(g, target, &lvalue1);
   }

   if (mir_is_null(value)) {
      vlog_check_array_size(target, rhs);
      mir_type_t context = vlog_assign_context(g, type, rhs);
      value = vlog_lower_with_context(g, rhs, context);
   }

   mir_value_t result = vlog_lower_assign_cast(g, target, type, value);
   mir_value_t cast = result;

   if (nlvalues == 1) {
      cast = vlog_stored_value(g, &lvalues[0], cast);
      type = mir_get_type(g->mu, cast);
   }

   // A concatenation can have both signals and local variables
   bool have_signal = false, have_vector = false;
   for (int i = 0; i < nlvalues; i++) {
      have_signal |= mir_is_signal(g->mu, lvalues[i].obj);
      have_vector |= mir_points_to_vector(g->mu, lvalues[i].obj);
   }

   if (have_signal) {
      mir_value_t unpacked;
      if (mir_is_vector(g->mu, cast)) {
         mir_value_t tmp = MIR_NULL_VALUE;
         if (targetsz > 1) {
            mir_type_t t_elem = mir_logic_type(g->mu);
            mir_type_t t_array = mir_carray_type(g->mu, targetsz, t_elem);
            tmp = vlog_get_temp(g, t_array);
         }

         unpacked = mir_build_unpack(g->mu, cast, 0, tmp);
      }
      else
         unpacked = cast;

      mir_type_t t_offset = mir_offset_type(g->mu);

      for (int i = 0, offset = 0; i < nlvalues;
           offset += lvalues[i].size, i++) {
         if (!mir_is_signal(g->mu, lvalues[i].obj))
            continue;

         mir_value_t nets = mir_build_array_ref(g->mu, lvalues[i].obj,
                                                lvalues[i].dst_offset);

         mir_block_t merge_bb = MIR_NULL_BLOCK;

         int64_t count_const;
         if (mir_get_const(g->mu, lvalues[i].count, &count_const)) {
            if (count_const == 0) {
               mir_comment(g->mu, "Out-of-range assignment");
               continue;
            }
         }
         else {
            mir_block_t guarded_bb = mir_add_block(g->mu);
            merge_bb = mir_add_block(g->mu);

            mir_value_t overlaps = mir_build_cmp(g->mu, MIR_CMP_NEQ,
                                                 lvalues[i].count,
                                                 mir_const(g->mu, t_offset, 0));
            mir_build_cond(g->mu, overlaps, guarded_bb, merge_bb);

            mir_set_cursor(g->mu, guarded_bb, MIR_APPEND);
         }

         mir_value_t pos = mir_build_add(g->mu, t_offset,
                                         mir_const(g->mu, t_offset, offset),
                                         lvalues[i].src_offset);
         mir_value_t src = vlog_element_ref(g, unpacked, pos);

         mir_build_deposit_signal(g->mu, nets, lvalues[i].count, src);

         if (!mir_is_null(merge_bb)) {
            mir_build_jump(g->mu, merge_bb);
            mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
         }
      }
   }

   if (have_vector) {
      mir_type_t t_offset = mir_offset_type(g->mu);

      for (int i = 0, offset = 0; i < nlvalues;
           offset += lvalues[i].size, i++) {
         if (!mir_points_to_vector(g->mu, lvalues[i].obj))
            continue;

         mir_block_t merge_bb = MIR_NULL_BLOCK;

         mir_type_t part_type;
         int64_t count_const;
         if (mir_get_const(g->mu, lvalues[i].count, &count_const)) {
            if (count_const == 0) {
               mir_comment(g->mu, "Out-of-range assignment");
               continue;
            }

            part_type = mir_vector_slice(g->mu, lvalues[i].type, count_const);
         }
         else {
            mir_block_t guarded_bb = mir_add_block(g->mu);
            merge_bb = mir_add_block(g->mu);

            part_type = lvalues[i].type;

            const int part_size = mir_get_size(g->mu, part_type);
            mir_value_t full = mir_const(g->mu, t_offset, part_size);
            mir_value_t is_full = mir_build_cmp(g->mu, MIR_CMP_EQ,
                                                lvalues[i].count, full);

            if (part_size > 1) {
               mir_block_t partial_bb = mir_add_block(g->mu);
               mir_build_cond(g->mu, is_full, guarded_bb, partial_bb);

               mir_set_cursor(g->mu, partial_bb, MIR_APPEND);

               mir_value_t base = mir_const(g->mu, t_offset, offset);
               mir_value_t pos = mir_build_add(g->mu, t_offset, base,
                                               lvalues[i].src_offset);
               vlog_lower_partial_store(g, &lvalues[i], cast, pos);
               mir_build_jump(g->mu, merge_bb);
            }
            else
               mir_build_cond(g->mu, is_full, guarded_bb, merge_bb);

            mir_set_cursor(g->mu, guarded_bb, MIR_APPEND);
         }

         mir_value_t pos = mir_build_add(g->mu, t_offset,
                                         mir_const(g->mu, t_offset, offset),
                                         lvalues[i].src_offset);

         // The parts of a concatenation may have different types
         const unsigned part_size = mir_get_size(g->mu, part_type);
         const bool part_signed = mir_get_signed(g->mu, part_type);
         mir_type_t slice_type =
            vlog_slice_type(g, type, part_size, part_signed);
         mir_value_t slice = mir_build_extract(g->mu, slice_type, cast, pos);
         mir_value_t part = mir_build_cast(g->mu, part_type, slice);

         vlog_kind_t kind = vlog_kind(nodes[i]);
         if (kind == V_MEMBER_REF
             && vlog_kind(vlog_get_type(vlog_value(nodes[i]))) == V_CLASS_DECL)
            kind = V_REF;   // Object is the class member itself
         else if (vlog_is_whole_store(g, &lvalues[i], part_type))
            kind = V_REF;

         switch (kind) {
         case V_REF:
            vlog_store_object(g, lvalues[i].obj, lvalues[i].nelems, part);
            break;
         default:
            {
               mir_value_t cur = vlog_load_object(g, &lvalues[i]);
               mir_value_t ins =
                  mir_build_insert(g->mu, part, cur, lvalues[i].dst_offset);
               vlog_store_object(g, lvalues[i].obj, lvalues[i].nelems, ins);
            }
            break;
         }

         if (!mir_is_null(merge_bb)) {
            mir_build_jump(g->mu, merge_bb);
            mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
         }
      }
   }

   if (!have_signal && !have_vector) {
      assert(nlvalues == 1);
      mir_build_store(g->mu, lvalues[0].obj, cast);
   }

   return result;
}

static void vlog_lower_unique_fail(vlog_gen_t *g, vlog_node_t check,
                                   unique_op_t op)
{
   // Violation of a unique, unique0 or priority qualifier.  The report is
   // made by the kernel at the end of the time step.

   if (g->constfunc)
      return;

   mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(check));
   vlog_string_op(g, op, mir_offset_type(g->mu), 1, locus);
}

static mir_value_t vlog_string_operand(vlog_gen_t *g, vlog_node_t v,
                                       mir_value_t value)
{
   // The result of $sformatf can be used without a cast as an operand of
   // the operators for vectors

   if (!vlog_has_string_type(g, value))
      return value;

   mir_type_t type = mir_vec4_type(g->mu, MAX(8, vlog_width(v)), false);
   return vlog_lower_cast(g, type, value);
}

static mir_value_t vlog_lower_unary(vlog_gen_t *g, vlog_node_t v,
                                    mir_type_t context)
{
   const vlog_unary_t op = vlog_subkind(v);
   const bool propagate_context =
      op == V_UNARY_BITNEG || op == V_UNARY_NEG || op == V_UNARY_IDENTITY;

   // An operand which is not real has its own width when the result is
   // converted to a real number
   if (!mir_is_null(context)
       && mir_get_class(g->mu, context) == MIR_TYPE_REAL)
      context = MIR_NULL_TYPE;

   mir_value_t input;
   if (propagate_context)
      input = vlog_lower_with_context(g, vlog_value(v), context);
   else
      input = vlog_lower_rvalue(g, vlog_value(v));

   input = vlog_string_operand(g, vlog_value(v), input);

   if (op == V_UNARY_IDENTITY)
      return input;

   if (mir_is_vector(g->mu, input)) {
      bool negate = false;
      mir_vec_op_t mop;
      switch (op) {
      case V_UNARY_BITNEG: mop = MIR_VEC_BIT_NOT; break;
      case V_UNARY_NOT:    mop = MIR_VEC_LOG_NOT; break;
      case V_UNARY_NEG:    mop = MIR_VEC_SUB; break;
      case V_UNARY_OR:     mop = MIR_VEC_BIT_OR; break;
      case V_UNARY_XOR:    mop = MIR_VEC_BIT_XOR; break;
      case V_UNARY_AND:    mop = MIR_VEC_BIT_AND; break;
      case V_UNARY_NAND:   mop = MIR_VEC_BIT_AND; negate = true; break;
      case V_UNARY_NOR:    mop = MIR_VEC_BIT_OR; negate = true; break;
      case V_UNARY_XNOR:   mop = MIR_VEC_BIT_XOR; negate = true; break;
      default:
         CANNOT_HANDLE(v);
      }

      mir_type_t itype = mir_get_type(g->mu, input);

      const mir_class_t class = mir_get_class(g->mu, itype);
      const bool is_signed = mir_get_signed(g->mu, itype);

      int size = mir_get_size(g->mu, itype);
      if (propagate_context && !mir_is_null(context))
         size = MAX(mir_get_size(g->mu, context), size);

      mir_type_t type;
      if (class == MIR_TYPE_VEC4)
         type = mir_vec4_type(g->mu, size, is_signed);
      else
         type = vlog_twostate_type(g, size, is_signed);

      mir_value_t cast = mir_build_cast(g->mu, type, input);
      mir_value_t result = mir_build_unary(g->mu, mop, type, cast);
      if (negate) {
         mir_type_t otype = mir_get_type(g->mu, result);
         assert(mir_get_size(g->mu, otype) == 1);

         result = mir_build_unary(g->mu, MIR_VEC_BIT_NOT, otype, result);
      }

      // The one bit result of a reduction operator is extended like any
      // other operand
      return vlog_widen_vector(g, result, context);
   }
   else {
      mir_type_t type = mir_get_type(g->mu, input);

      switch (vlog_subkind(v)) {
      case V_UNARY_NEG:
         return mir_build_neg(g->mu, type, input);
      case V_UNARY_NOT:
         {
            mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
            mir_value_t not = mir_build_not(g->mu, vlog_lower_test(g, input));
            return vlog_widen_vector(g, mir_build_cast(g->mu, t_logic, not),
                                     context);
         }
      default:
         CANNOT_HANDLE(v);
      }
   }
}

static bool vlog_has_side_effects(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
   case V_NUMBER:
   case V_REAL:
   case V_STRING:
      return false;
   case V_UNARY:
      return vlog_has_side_effects(vlog_value(v));
   case V_MEMBER_REF:
      // The simulation stops if the handle is null
      return vlog_is_class_member(v) || vlog_has_side_effects(vlog_value(v));
   case V_BINARY:
      return vlog_has_side_effects(vlog_left(v))
         || vlog_has_side_effects(vlog_right(v));
   case V_PART_SELECT:
      return vlog_has_side_effects(vlog_value(v))
         || vlog_has_side_effects(vlog_left(v))
         || vlog_has_side_effects(vlog_right(v));
   case V_COND_EXPR:
      return vlog_has_side_effects(vlog_value(v))
         || vlog_has_side_effects(vlog_left(v))
         || vlog_has_side_effects(vlog_right(v));
   case V_BIT_SELECT:
      // There may be a warning for an associative array
      if (vlog_has_assoc_select(v) || vlog_has_side_effects(vlog_value(v)))
         return true;
      // Fall-through
   case V_CONCAT:
   case V_STREAM:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (vlog_has_side_effects(vlog_param(v, i)))
               return true;
         }

         return false;
      }
   case V_INSIDE:
   case V_METHOD_CALL:
      {
         if (vlog_is_queue_method(v)
             || vlog_has_side_effects(vlog_value(v)))
            return true;

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (vlog_has_side_effects(vlog_param(v, i)))
               return true;
         }

         return false;
      }
   case V_VALUE_RANGE:
      return vlog_has_side_effects(vlog_left(v))
         || vlog_has_side_effects(vlog_right(v));
   case V_ARRAY_METHOD:
      if (vlog_params(v) > 0 && !vlog_is_array_update(v)
          && vlog_has_side_effects(vlog_param(v, 0)))
         return true;

      return vlog_method_target(v) != NULL
         || vlog_has_side_effects(vlog_value(v))
         || (vlog_has_left(v) && vlog_has_side_effects(vlog_left(v)));
   case V_EMPTY:
      return false;
   case V_SYS_FCALL:
      // The argument is only used for its type or size
      return vlog_subkind(v) != V_SYSTF_SIZE
         || vlog_has_side_effects(vlog_param(v, 0));
   default:
      return true;
   }
}

static mir_value_t vlog_cast_unsigned(vlog_gen_t *g, mir_value_t value)
{
   if (!mir_is_vector(g->mu, value))
      return value;

   mir_type_t type = mir_get_type(g->mu, value);
   if (!mir_get_signed(g->mu, type))
      return value;

   mir_type_t utype = mir_vec4_type(g->mu, mir_get_size(g->mu, type), false);
   return mir_build_cast(g->mu, utype, value);
}

static mir_value_t vlog_widen_vector(vlog_gen_t *g, mir_value_t value,
                                     mir_type_t context)
{
   if (mir_is_null(context))
      return value;
   else if (!mir_is_vector(g->mu, value))
      return value;

   mir_class_t class = mir_get_class(g->mu, context);
   if (class != MIR_TYPE_VEC2 && class != MIR_TYPE_VEC4)
      return value;

   if (vlog_has_string_type(g, value)) {
      const int size = mir_get_size(g->mu, context);
      return vlog_lower_cast(g, mir_vec4_type(g->mu, size, false), value);
   }

   mir_type_t type = mir_get_type(g->mu, value);

   const bool value_issigned = mir_get_signed(g->mu, type);
   const int value_size = mir_get_size(g->mu, type);

   const bool context_issigned = mir_get_signed(g->mu, context);
   const int context_size = mir_get_size(g->mu, context);

   if (context_size <= value_size && context_issigned == value_issigned)
      return value;

   const int size = MAX(context_size, value_size);
   mir_comment(g->mu, "Widen to %d from context", size);

   if (!context_issigned && value_issigned)
      value = vlog_cast_unsigned(g, value);

   // The X and Z bits of the operands must be kept until the result is
   // converted to a two-state type

   mir_type_t wide;
   if (mir_is(g->mu, value, MIR_TYPE_VEC2) && class == MIR_TYPE_VEC2)
      wide = vlog_twostate_type(g, size, context_issigned);
   else
      wide = mir_vec4_type(g->mu, size, context_issigned);

   return mir_build_cast(g->mu, wide, value);
}

static mir_value_t vlog_lower_vector_shift(vlog_gen_t *g, vlog_binary_t binop,
                                           mir_value_t left, mir_value_t right,
                                           mir_type_t context)
{
   mir_type_t ltype = mir_get_type(g->mu, left);
   mir_type_t rtype = mir_get_type(g->mu, right);

   const mir_class_t lclass = mir_get_class(g->mu, ltype);
   const mir_class_t rclass = mir_get_class(g->mu, rtype);

   const int lsize = mir_get_size(g->mu, ltype);
   const int rsize = mir_get_size(g->mu, rtype);

   const bool lsigned = mir_get_signed(g->mu, ltype);

   mir_type_t type;
   if (lclass == MIR_TYPE_VEC4 || rclass == MIR_TYPE_VEC4)
      type = mir_vec4_type(g->mu, lsize, lsigned);
   else
      type = mir_vec2_type(g->mu, lsize, lsigned);

   mir_type_t urtype = mir_vec4_type(g->mu, rsize, false);
   mir_value_t zext = mir_build_cast(g->mu, urtype, right);

   if (rsize > lsize) {
      // Handle large shifts that cannot be represented in LHS type
      mir_type_t t_uint32 = mir_vec2_type(g->mu, 32, false);
      mir_value_t limit = mir_const_vec(g->mu, t_uint32, lsize, 0);
      mir_value_t cast = mir_build_cast(g->mu, urtype, limit);
      mir_value_t geq = mir_build_binary(g->mu, MIR_VEC_GEQ, urtype,
                                         zext, cast);
      zext = mir_build_select(g->mu, urtype, vlog_lower_test(g, geq),
                              cast, zext);
   }

   mir_value_t lcast = mir_build_cast(g->mu, type, left);
   mir_value_t rcast = mir_build_cast(g->mu, type, zext);

   if (rsize > lsize && rclass == MIR_TYPE_VEC4) {
      // The X and Z bits of the shift amount may be lost in the cast
      mir_value_t known = mir_build_defined(g->mu, right);
      rcast = mir_build_select(g->mu, type, known, rcast,
                               vlog_lower_x(g, type));
   }

   mir_vec_op_t mop;
   switch (binop) {
   case V_BINARY_SHIFT_LL:
   case V_BINARY_SHIFT_LA: mop = MIR_VEC_SLL; break;
   case V_BINARY_SHIFT_RL: mop = MIR_VEC_SRL; break;
   case V_BINARY_SHIFT_RA: mop = lsigned ? MIR_VEC_SRA : MIR_VEC_SRL; break;
   case V_BINARY_EXP:      mop = MIR_VEC_EXP; break;
   default:                should_not_reach_here();
   }

   return mir_build_binary(g->mu, mop, type, lcast, rcast);
}

static mir_value_t vlog_lower_vector_binary(vlog_gen_t *g, vlog_binary_t binop,
                                            mir_value_t left, mir_value_t right,
                                            mir_type_t context)
{
   mir_type_t ltype = mir_get_type(g->mu, left);
   mir_type_t rtype = mir_get_type(g->mu, right);

   const mir_class_t lclass = mir_get_class(g->mu, ltype);
   const mir_class_t rclass = mir_get_class(g->mu, rtype);

   const int lsize = mir_get_size(g->mu, ltype);
   const int rsize = mir_get_size(g->mu, rtype);

   // The result of these is X if the right operand is zero
   const bool maybe_x = binop == V_BINARY_DIVIDE || binop == V_BINARY_MOD;

   const bool lsigned = mir_get_signed(g->mu, ltype);
   const bool rsigned = mir_get_signed(g->mu, rtype);

   bool is_signed = lsigned && rsigned;

   int size = MAX(lsize, rsize);
   if (!mir_is_null(context)) {
      mir_class_t class = mir_get_class(g->mu, context);
      if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4)
         size = MAX(mir_get_size(g->mu, context), size);
   }

   mir_type_t type;
   if (lclass == MIR_TYPE_VEC4 || rclass == MIR_TYPE_VEC4 || maybe_x)
      type = mir_vec4_type(g->mu, size, is_signed);
   else
      type = vlog_twostate_type(g, size, is_signed);

   const bool unsigned_numeric =
      binop == V_BINARY_PLUS || binop == V_BINARY_MINUS
      || binop == V_BINARY_TIMES || binop == V_BINARY_DIVIDE
      || binop == V_BINARY_MOD
      || binop == V_BINARY_LT || binop == V_BINARY_LEQ
      || binop == V_BINARY_GT || binop == V_BINARY_GEQ
      || binop == V_BINARY_LOG_EQ || binop == V_BINARY_LOG_NEQ
      || binop == V_BINARY_WILD_EQ || binop == V_BINARY_WILD_NEQ;

   if (unsigned_numeric && !is_signed) {
      // Mixed signedness binary expressions are evaluated as unsigned, so
      // signed operands must not be sign-extended when resized
      left = vlog_cast_unsigned(g, left);
      right = vlog_cast_unsigned(g, right);
   }

   mir_value_t lcast = mir_build_cast(g->mu, type, left);
   mir_value_t rcast = mir_build_cast(g->mu, type, right);

   bool negate = false;
   mir_vec_op_t mop;
   switch (binop) {
   case V_BINARY_AND:      mop = MIR_VEC_BIT_AND; break;
   case V_BINARY_OR:       mop = MIR_VEC_BIT_OR; break;
   case V_BINARY_XOR:      mop = MIR_VEC_BIT_XOR; break;
   case V_BINARY_XNOR:     mop = MIR_VEC_BIT_XOR; negate = true; break;
   case V_BINARY_NAND:     mop = MIR_VEC_BIT_AND; negate = true; break;
   case V_BINARY_NOR:      mop = MIR_VEC_BIT_OR; negate = true; break;
   case V_BINARY_LOG_AND:  mop = MIR_VEC_LOG_AND; break;
   case V_BINARY_LOG_OR:   mop = MIR_VEC_LOG_OR; break;
   case V_BINARY_LT:       mop = MIR_VEC_LT; break;
   case V_BINARY_LEQ:      mop = MIR_VEC_LEQ; break;
   case V_BINARY_GT:       mop = MIR_VEC_GT; break;
   case V_BINARY_GEQ:      mop = MIR_VEC_GEQ; break;
   case V_BINARY_LOG_EQ:   mop = MIR_VEC_LOG_EQ; break;
   case V_BINARY_LOG_NEQ:  mop = MIR_VEC_LOG_NEQ; break;
   case V_BINARY_CASE_EQ:  mop = MIR_VEC_CASE_EQ; break;
   case V_BINARY_CASE_NEQ: mop = MIR_VEC_CASE_NEQ; break;
   case V_BINARY_WILD_EQ:  mop = MIR_VEC_WILD_EQ; break;
   case V_BINARY_WILD_NEQ: mop = MIR_VEC_WILD_NEQ; break;
   case V_BINARY_PLUS:     mop = MIR_VEC_ADD; break;
   case V_BINARY_MINUS:    mop = MIR_VEC_SUB; break;
   case V_BINARY_TIMES:    mop = MIR_VEC_MUL; break;
   case V_BINARY_DIVIDE:   mop = MIR_VEC_DIV; break;
   case V_BINARY_MOD:      mop = MIR_VEC_MOD; break;
   default:                should_not_reach_here();
   }

   mir_value_t result = mir_build_binary(g->mu, mop, type, lcast, rcast);
   if (negate) {
      mir_type_t otype = mir_get_type(g->mu, result);
      return mir_build_unary(g->mu, MIR_VEC_BIT_NOT, otype, result);
   }

   return result;
}

static mir_value_t vlog_lower_power(vlog_gen_t *g, mir_value_t left,
                                    mir_value_t right, mir_type_t context)
{
   // The exponent is self-determined and only the sign of the base
   // determines the sign of the result

   mir_type_t ltype = mir_get_type(g->mu, left);
   mir_type_t rtype = mir_get_type(g->mu, right);

   const bool lsigned = mir_get_signed(g->mu, ltype);
   const bool rsigned = mir_get_signed(g->mu, rtype);

   int size = mir_get_size(g->mu, ltype);
   if (!mir_is_null(context)) {
      mir_class_t class = mir_get_class(g->mu, context);
      if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4)
         size = MAX(mir_get_size(g->mu, context), size);
   }

   // An unsigned base needs one more bit to not be taken as negative
   int op_size = MAX(size, mir_get_size(g->mu, rtype));
   if (rsigned && !lsigned)
      op_size = MAX(op_size, mir_get_size(g->mu, ltype) + 1);

   mir_type_t t_op = mir_vec4_type(g->mu, op_size, rsigned);
   mir_value_t lcast = mir_build_cast(g->mu, t_op, left);
   mir_value_t rcast = mir_build_cast(g->mu, t_op, right);

   mir_value_t result =
      mir_build_binary(g->mu, MIR_VEC_EXP, t_op, lcast, rcast);

   return mir_build_cast(g->mu, mir_vec4_type(g->mu, size, lsigned), result);
}

static mir_value_t vlog_lower_string_compare(vlog_gen_t *g, vlog_node_t v,
                                             mir_type_t context)
{
   mir_value_t left = vlog_lower_string(g, vlog_left(v));
   mir_value_t right = vlog_lower_string(g, vlog_right(v));

   mir_value_t result =
      vlog_compare_strings(g, vlog_subkind(v), left, right);
   return vlog_widen_vector(g, result, context);
}

static bool vlog_is_string_compare(vlog_node_t v)
{
   switch (vlog_subkind(v)) {
   case V_BINARY_LOG_EQ:
   case V_BINARY_CASE_EQ:
   case V_BINARY_LOG_NEQ:
   case V_BINARY_CASE_NEQ:
   case V_BINARY_LT:
   case V_BINARY_LEQ:
   case V_BINARY_GT:
   case V_BINARY_GEQ:
      return vlog_is_string(vlog_left(v)) || vlog_is_string(vlog_right(v));
   default:
      return false;
   }
}

static mir_value_t vlog_lower_array_equal(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t left = vlog_left(v), right = vlog_right(v);

   vlog_binary_t op;
   bool negate = false;
   switch (vlog_subkind(v)) {
   case V_BINARY_LOG_NEQ:
      negate = true;
      // Fall-through
   case V_BINARY_LOG_EQ:
      op = V_BINARY_LOG_EQ;
      break;
   case V_BINARY_CASE_NEQ:
      negate = true;
      // Fall-through
   case V_BINARY_CASE_EQ:
      op = V_BINARY_CASE_EQ;
      break;
   default:
      fatal_at(vlog_loc(v), "sorry, a dynamic array cannot be used as a whole "
               "here");
   }

   const array_type_t type =
      vlog_array_type(vlog_is_dynamic(left) ? left : right);
   if (!type.dynamic)
      fatal_at(vlog_loc(v), "sorry, structures and arrays of fixed size which "
               "have a dynamic array or a queue inside cannot be compared");

   mir_value_t lvalue = vlog_lower_to_array(g, &type, left, true);
   mir_value_t rvalue = vlog_lower_to_array(g, &type, right, true);
   mir_value_t result =
      vlog_compare_arrays(g, v, op, type.dim, type.elem, lvalue, rvalue);

   if (negate) {
      mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
      return mir_build_unary(g->mu, MIR_VEC_LOG_NOT, t_logic, result);
   }

   return result;
}

static mir_value_t vlog_lower_binary(vlog_gen_t *g, vlog_node_t v,
                                     mir_type_t context)
{
   if (vlog_is_string_compare(v))
      return vlog_lower_string_compare(g, v, context);
   else if (vlog_is_array_copy(vlog_left(v), vlog_right(v))
            || vlog_holds_arrays(vlog_left(v)))
      return vlog_widen_vector(g, vlog_lower_array_equal(g, v), context);

   const vlog_binary_t op = vlog_subkind(v);

   if (vlog_kind(vlog_left(v)) == V_NULL && vlog_kind(vlog_right(v)) == V_NULL
       && !vlog_has_type(vlog_left(v)) && !vlog_has_type(vlog_right(v))) {
      // There is no class for the handles
      const bool equal = op == V_BINARY_LOG_EQ || op == V_BINARY_CASE_EQ;
      mir_value_t result =
         mir_const_vec(g->mu, mir_vec2_type(g->mu, 1, false), equal, 0);
      return vlog_widen_vector(g, result, context);
   }

   const bool propagate_context =
      op == V_BINARY_AND || op == V_BINARY_OR || op == V_BINARY_XOR
      || op == V_BINARY_XNOR || op == V_BINARY_NAND || op == V_BINARY_NOR
      || op == V_BINARY_PLUS || op == V_BINARY_MINUS || op == V_BINARY_TIMES
      || op == V_BINARY_DIVIDE || op == V_BINARY_MOD || op == V_BINARY_EXP;
   const bool is_logical = op == V_BINARY_LOG_AND || op == V_BINARY_LOG_OR;
   const bool rhs_self_determined =
      op == V_BINARY_SHIFT_LA || op == V_BINARY_SHIFT_LL
      || op == V_BINARY_SHIFT_RA || op == V_BINARY_SHIFT_RL || is_logical;

   vlog_node_t lhs_expr = vlog_left(v), rhs_expr = vlog_right(v);
   vlog_check_array_size(lhs_expr, rhs_expr);

   mir_type_t type = context;
   if (is_logical)
      type = MIR_NULL_TYPE;   // Both operands are self-determined
   else if (!rhs_self_determined
            && (vlog_is_real(lhs_expr) || vlog_is_real(rhs_expr))) {
      // An operand that is not real is self-determined and then converted
      // to real, see 1800-2023 section 11.8.1
      type = MIR_NULL_TYPE;
   }
   else if (!rhs_self_determined) {
      int size = vlog_width(lhs_expr);
      bool issigned = vlog_is_signed(lhs_expr);
      if (op != V_BINARY_EXP) {
         size = MAX(size, vlog_width(rhs_expr));
         issigned &= vlog_is_signed(rhs_expr);
      }
      if (propagate_context && !mir_is_null(context)) {
         mir_class_t class = mir_get_class(g->mu, context);
         if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4) {
            size = MAX(size, mir_get_size(g->mu, context));
            issigned &= mir_get_signed(g->mu, context);
         }
      }

      type = mir_vec4_type(g->mu, size, issigned);
   }

   mir_value_t left = vlog_lower_with_context(g, lhs_expr, type);
   left = vlog_string_operand(g, lhs_expr, left);

   // For short-circuiting operators check if the RHS can have side effects
   mir_block_t guard_bb = MIR_NULL_BLOCK, skip_bb = MIR_NULL_BLOCK;
   mir_value_t var = MIR_NULL_VALUE;
   if (is_logical && vlog_has_side_effects(rhs_expr)) {
      guard_bb = mir_add_block(g->mu);
      skip_bb = mir_add_block(g->mu);

      // TODO: use a phi
      mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
      var = mir_add_var(g->mu, t_logic, MIR_NULL_STAMP,
                        ident_uniq("shortcircuit"), MIR_VAR_TEMP);

      mir_value_t def = mir_const_vec(g->mu, t_logic, op == V_BINARY_LOG_OR, 0);
      mir_build_store(g->mu, var, def);

      // The right operand must be evaluated if the left is unknown
      mir_value_t skip = left;
      if (op == V_BINARY_LOG_AND && mir_is_vector(g->mu, left))
         skip = mir_build_unary(g->mu, MIR_VEC_LOG_NOT,
                                mir_get_type(g->mu, left), left);
      else if (op == V_BINARY_LOG_AND)
         skip = mir_build_not(g->mu, vlog_lower_test(g, left));

      mir_build_cond(g->mu, vlog_lower_test(g, skip), skip_bb, guard_bb);

      mir_set_cursor(g->mu, guard_bb, MIR_APPEND);
   }

   mir_value_t right;
   if (rhs_self_determined || op == V_BINARY_EXP)
      right = vlog_lower_rvalue(g, rhs_expr);
   else
      right = vlog_lower_with_context(g, rhs_expr, type);

   right = vlog_string_operand(g, rhs_expr, right);

   mir_value_t result;
   if (mir_is_vector(g->mu, left) && mir_is_vector(g->mu, right)) {
      switch (op) {
      case V_BINARY_SHIFT_LL:
      case V_BINARY_SHIFT_LA:
      case V_BINARY_SHIFT_RL:
      case V_BINARY_SHIFT_RA:
         result = vlog_lower_vector_shift(g, op, left, right, context);
         break;
      case V_BINARY_EXP:
         result = vlog_lower_power(g, left, right, context);
         break;
      default:
         result = vlog_lower_vector_binary(g, op, left, right, context);
         break;
      }
   }
   else {
      mir_type_t ltype = mir_get_type(g->mu, left);
      mir_type_t rtype = mir_get_type(g->mu, right);

      if (mir_get_class(g->mu, ltype) == MIR_TYPE_REAL)
         right = vlog_lower_cast(g, (rtype = ltype), right);
      else if (mir_get_class(g->mu, rtype) == MIR_TYPE_REAL)
         left = vlog_lower_cast(g, (ltype = rtype), left);

      switch (op) {
      case V_BINARY_LOG_EQ:
      case V_BINARY_CASE_EQ:
         result = mir_build_cmp(g->mu, MIR_CMP_EQ, left, right);
         break;
      case V_BINARY_LOG_NEQ:
      case V_BINARY_CASE_NEQ:
         result = mir_build_cmp(g->mu, MIR_CMP_NEQ, left, right);
         break;
      case V_BINARY_LT:
         result = mir_build_cmp(g->mu, MIR_CMP_LT, left, right);
         break;
      case V_BINARY_LEQ:
         result = mir_build_cmp(g->mu, MIR_CMP_LEQ, left, right);
         break;
      case V_BINARY_GT:
         result = mir_build_cmp(g->mu, MIR_CMP_GT, left, right);
         break;
      case V_BINARY_GEQ:
         result = mir_build_cmp(g->mu, MIR_CMP_GEQ, left, right);
         break;
      case V_BINARY_TIMES:
         result = mir_build_mul(g->mu, ltype, left, right);
         break;
      case V_BINARY_LOG_AND:
         result = mir_build_and(g->mu, vlog_lower_test(g, left),
                                vlog_lower_test(g, right));
         break;
      case V_BINARY_LOG_OR:
         result = mir_build_or(g->mu, vlog_lower_test(g, left),
                               vlog_lower_test(g, right));
         break;
      case V_BINARY_DIVIDE:
         result = mir_build_div(g->mu, ltype, left, right);
         break;
      case V_BINARY_EXP:
         result = mir_build_exp(g->mu, ltype, left, right);
         break;
      case V_BINARY_PLUS:
         result = mir_build_add(g->mu, ltype, left, right);
         break;
      case V_BINARY_MINUS:
         result = mir_build_sub(g->mu, ltype, left, right);
         break;
      default:
         CANNOT_HANDLE(v);
      }

      // Comparisons and logical operators always have a one bit result
      if (mir_equals(mir_get_type(g->mu, result), mir_bool_type(g->mu))) {
         mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
         result = mir_build_cast(g->mu, t_logic, result);
      }
   }

   mir_value_t loaded;
   if (mir_is_null(var))
      loaded = result;
   else {
      mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
      mir_build_store(g->mu, var, mir_build_cast(g->mu, t_logic, result));
      mir_build_jump(g->mu, skip_bb);

      mir_set_cursor(g->mu, skip_bb, MIR_APPEND);

      loaded = mir_build_load(g->mu, var);
   }

   return vlog_widen_vector(g, loaded, context);
}

static mir_value_t vlog_compare_strings(vlog_gen_t *g, vlog_binary_t subk,
                                        mir_value_t left, mir_value_t right)
{
   mir_vec_op_t op;
   switch (subk) {
   case V_BINARY_LOG_EQ:
   case V_BINARY_CASE_EQ:  op = MIR_VEC_LOG_EQ; break;
   case V_BINARY_LOG_NEQ:
   case V_BINARY_CASE_NEQ: op = MIR_VEC_LOG_NEQ; break;
   case V_BINARY_LT:       op = MIR_VEC_LT; break;
   case V_BINARY_LEQ:      op = MIR_VEC_LEQ; break;
   case V_BINARY_GT:       op = MIR_VEC_GT; break;
   case V_BINARY_GEQ:      op = MIR_VEC_GEQ; break;
   default:                should_not_reach_here();
   }

   mir_type_t type;
   if (op == MIR_VEC_LOG_EQ || op == MIR_VEC_LOG_NEQ) {
      // Equal strings are the same entry in the table
      type = mir_vec2_type(g->mu, 32, false);
      left = mir_build_cast(g->mu, type, left);
      right = mir_build_cast(g->mu, type, right);
   }
   else {
      type = mir_vec2_type(g->mu, 32, true);
      left = vlog_string_op(g, VSTRING_COMPARE, type, 2, left, right);
      right = mir_const_vec(g->mu, type, 0, 0);
   }

   return mir_build_binary(g->mu, op, type, left, right);
}

static mir_value_t vlog_compare_reals(vlog_gen_t *g, vlog_binary_t op,
                                      mir_value_t left, mir_value_t right)
{
   mir_type_t t_double = mir_double_type(g->mu);
   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);

   mir_cmp_t cmp = MIR_CMP_EQ;
   if (op == V_BINARY_GEQ)
      cmp = MIR_CMP_GEQ;
   else if (op == V_BINARY_LEQ)
      cmp = MIR_CMP_LEQ;

   mir_value_t result = mir_build_cmp(g->mu, cmp,
                                      vlog_lower_cast(g, t_double, left),
                                      vlog_lower_cast(g, t_double, right));
   return mir_build_cast(g->mu, t_logic, result);
}

static mir_value_t vlog_lower_inside_value(vlog_gen_t *g, vlog_binary_t op,
                                           vlog_node_t value,
                                           mir_value_t shared,
                                           mir_value_t right)
{
   // Compare with an element of an array

   if (vlog_is_string(value)) {
      if (mir_is_null(shared))
         shared = vlog_lower_string(g, value);

      return vlog_compare_strings(g, V_BINARY_LOG_EQ, shared, right);
   }

   if (vlog_is_real(value) || mir_is(g->mu, right, MIR_TYPE_REAL)) {
      if (mir_is_null(shared))
         shared = vlog_lower_rvalue(g, value);

      return vlog_compare_reals(g, op, shared, right);
   }

   mir_type_t rtype = mir_get_type(g->mu, right);
   const int size = MAX(vlog_width(value), mir_get_size(g->mu, rtype));
   const bool is_signed =
      vlog_is_signed(value) && mir_get_signed(g->mu, rtype);
   mir_type_t type = mir_vec4_type(g->mu, size, is_signed);

   mir_value_t left = shared;
   if (mir_is_null(shared))
      left = vlog_lower_with_context(g, value, type);

   return vlog_lower_vector_binary(g, op, left, right, type);
}

static mir_value_t vlog_lower_inside_array(vlog_gen_t *g, vlog_node_t value,
                                           mir_value_t shared,
                                           const array_info_t *info,
                                           mir_value_t handle)
{
   // Compare with each element of an array, see 1800-2023 section 11.4.13

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
   mir_value_t var = mir_add_var(g->mu, t_logic, MIR_NULL_STAMP,
                                 ident_uniq("inside"), MIR_VAR_TEMP);
   mir_build_store(g->mu, var, mir_const_vec(g->mu, t_logic, 0, 0));

   open_array_t array;
   vlog_open_array(g, info, handle, &array);

   mir_value_t count =
      mir_build_mul(g->mu, t_offset, array.count,
                    mir_const(g->mu, t_offset, info->nelems));

   vlog_each_t each;
   mir_value_t i = vlog_each_start(g, &each, count);
   mir_value_t elem =
      mir_build_load(g->mu, mir_build_array_ref(g->mu, array.data, i));

   mir_value_t match;
   if (info->leaf == NULL) {
      vlog_shape_t shape = info->elem;
      while (!vlog_is_dynamic_dim(vlog_shape_dim(shape, 0)))
         shape = vlog_shape_elem(shape);

      if (vlog_is_assoc_dim(vlog_shape_dim(shape, 0)))
         elem = vlog_string_op(g, ASSOC_VALUES, vlog_handle_type(g), 1, elem);

      array_info_t inner;
      vlog_get_array_info(g, vlog_shape_elem(shape), &inner);
      match = vlog_lower_inside_array(g, value, shared, &inner, elem);
   }
   else if (!mir_is_vector(g->mu, elem)
            && !mir_is(g->mu, elem, MIR_TYPE_REAL))
      fatal_at(vlog_loc(value), "sorry, the inside operator is not supported "
               "for arrays with elements of this type");
   else {
      if (!mir_is_null(info->ti->real))
         elem = vlog_bits_to_real(g, elem);

      match = vlog_lower_inside_value(g, V_BINARY_WILD_EQ, value, shared, elem);
   }

   mir_value_t any =
      mir_build_binary(g->mu, MIR_VEC_LOG_OR, t_logic,
                       mir_build_load(g->mu, var),
                       mir_build_cast(g->mu, t_logic, match));
   mir_build_store(g->mu, var, any);
   vlog_each_end(g, &each);

   return mir_build_load(g->mu, var);
}

static mir_value_t vlog_lower_inside_compare(vlog_gen_t *g, vlog_binary_t op,
                                             vlog_node_t value,
                                             mir_value_t shared,
                                             vlog_node_t item)
{
   if (vlog_is_string(value)) {
      mir_value_t left = shared;
      if (mir_is_null(shared))
         left = vlog_lower_string(g, value);

      if (op == V_BINARY_WILD_EQ)
         op = V_BINARY_LOG_EQ;

      return vlog_compare_strings(g, op, left, vlog_lower_string(g, item));
   }

   if (vlog_is_real(value) || vlog_is_real(item)) {
      mir_value_t left = shared;
      if (mir_is_null(shared))
         left = vlog_lower_rvalue(g, value);

      return vlog_compare_reals(g, op, left, vlog_lower_rvalue(g, item));
   }

   // The type of each comparison is determined separately

   const int size = MAX(vlog_width(value), vlog_width(item));
   const bool is_signed = vlog_is_signed(value) && vlog_is_signed(item);
   mir_type_t type = mir_vec4_type(g->mu, size, is_signed);

   mir_value_t left = shared;
   if (mir_is_null(shared))
      left = vlog_lower_with_context(g, value, type);

   mir_value_t right = vlog_lower_with_context(g, item, type);
   return vlog_lower_vector_binary(g, op, left, right, type);
}

static mir_value_t vlog_lower_inside_shared(vlog_gen_t *g, vlog_node_t v)
{
   // The left operand must only be evaluated once
   if (vlog_has_side_effects(v))
      return vlog_lower_rvalue(g, v);
   else
      return MIR_NULL_VALUE;
}

static mir_value_t vlog_lower_inside(vlog_gen_t *g, vlog_node_t value,
                                     mir_value_t shared, vlog_node_t list)
{
   // The result is the logical OR of comparing each item, see 1800-2023
   // section 11.4.13

   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
   mir_value_t result = MIR_NULL_VALUE;

   const int nparams = vlog_params(list);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(list, i);

      mir_value_t match = MIR_NULL_VALUE;
      if (vlog_kind(p) == V_VALUE_RANGE) {
         vlog_node_t left = vlog_left(p), right = vlog_right(p);

         if (vlog_kind(left) != V_EMPTY)
            match = vlog_lower_inside_compare(g, V_BINARY_GEQ, value,
                                              shared, left);

         if (vlog_kind(right) != V_EMPTY) {
            mir_value_t cmp = vlog_lower_inside_compare(g, V_BINARY_LEQ, value,
                                                        shared, right);
            if (mir_is_null(match))
               match = cmp;
            else
               match = mir_build_binary(g->mu, MIR_VEC_LOG_AND, t_logic,
                                        match, cmp);
         }

         if (mir_is_null(match))
            match = mir_const_vec(g->mu, t_logic, 1, 0);
      }
      else if (vlog_is_dynamic(p) || vlog_is_array(p)) {
         array_info_t info;
         mir_value_t handle = vlog_lower_as_array(g, p, &info);
         match = vlog_lower_inside_array(g, value, shared, &info, handle);
      }
      else
         match = vlog_lower_inside_compare(g, V_BINARY_WILD_EQ, value,
                                           shared, p);

      if (mir_is_null(result))
         result = match;
      else
         result = mir_build_binary(g->mu, MIR_VEC_LOG_OR, t_logic,
                                   result, match);
   }

   return result;
}

static void vlog_save_index(vlog_gen_t *g, vlog_node_t v)
{
   if (!vlog_has_side_effects(v))
      return;

   const saved_value_t new = { v, vlog_lower_rvalue(g, v) };
   APUSH(g->saved, new);
}

static void vlog_save_indexes(vlog_gen_t *g, vlog_node_t v)
{
   // The target of an assignment operator is read and written but the
   // expressions in it must only be evaluated once, see 1800-2023 section
   // 11.4.1

   switch (vlog_kind(v)) {
   case V_BIT_SELECT:
      {
         vlog_save_indexes(g, vlog_value(v));

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            vlog_save_index(g, vlog_param(v, i));
      }
      break;
   case V_PART_SELECT:
      vlog_save_indexes(g, vlog_value(v));
      vlog_save_index(g, vlog_left(v));
      break;
   case V_MEMBER_REF:
      vlog_save_indexes(g, vlog_value(v));
      break;
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            vlog_save_indexes(g, vlog_param(v, i));
      }
      break;
   default:
      break;
   }
}

static mir_value_t vlog_lower_old_value(vlog_gen_t *g, vlog_node_t target)
{
   // It is not an error if there is no element in an associative array, see
   // 1800-2023 section 7.8.7

   const bool save_quiet = g->quiet;
   g->quiet = true;

   mir_value_t value = vlog_lower_rvalue(g, target);

   g->quiet = save_quiet;
   return value;
}

static mir_value_t vlog_lower_operator_assignment(vlog_gen_t *g, vlog_node_t v)
{
   // The value is that of the binary expression "target op expression",
   // see 1800-2023 section 11.4.1

   vlog_node_t target = vlog_target(v), expr = vlog_value(v);

   vlog_binary_t op;
   switch (vlog_subkind(v)) {
   case V_ASSIGN_EQUALS:
      return vlog_assign_variable(g, target, MIR_NULL_VALUE, expr);
   case V_ASSIGN_PLUS:     op = V_BINARY_PLUS; break;
   case V_ASSIGN_MINUS:    op = V_BINARY_MINUS; break;
   case V_ASSIGN_TIMES:    op = V_BINARY_TIMES; break;
   case V_ASSIGN_DIVIDE:   op = V_BINARY_DIVIDE; break;
   case V_ASSIGN_MOD:      op = V_BINARY_MOD; break;
   case V_ASSIGN_AND:      op = V_BINARY_AND; break;
   case V_ASSIGN_OR:       op = V_BINARY_OR; break;
   case V_ASSIGN_XOR:      op = V_BINARY_XOR; break;
   case V_ASSIGN_SHIFT_LL: op = V_BINARY_SHIFT_LL; break;
   case V_ASSIGN_SHIFT_LA: op = V_BINARY_SHIFT_LA; break;
   case V_ASSIGN_SHIFT_RL: op = V_BINARY_SHIFT_RL; break;
   case V_ASSIGN_SHIFT_RA: op = V_BINARY_SHIFT_RA; break;
   default:
      CANNOT_HANDLE(v);
   }

   const int nsaved = g->saved.count;
   vlog_save_indexes(g, target);

   mir_value_t cur, value;
   switch (op) {
   case V_BINARY_SHIFT_LL:
   case V_BINARY_SHIFT_LA:
   case V_BINARY_SHIFT_RL:
   case V_BINARY_SHIFT_RA:
      value = vlog_lower_rvalue(g, expr);
      cur = vlog_lower_old_value(g, target);
      value = vlog_lower_vector_shift(g, op, cur, value, MIR_NULL_TYPE);
      break;
   default:
      {
         const int size = MAX(vlog_width(target), vlog_width(expr));
         const bool is_signed = vlog_is_signed(target) && vlog_is_signed(expr);
         mir_type_t context = mir_vec4_type(g->mu, size, is_signed);

         // An operand that is not real is self-determined if the other is
         if (vlog_is_real(target) || vlog_is_real(expr))
            value = vlog_lower_rvalue(g, expr);
         else
            value = vlog_lower_with_context(g, expr, context);

         cur = vlog_lower_old_value(g, target);

         int64_t known;
         if (mir_is(g->mu, cur, MIR_TYPE_VEC2) && vlog_is_const(expr)
             && mir_get_const(g->mu, mir_build_defined(g->mu, value), &known)
             && known) {
            // Avoid four-state arithmetic
            context = vlog_twostate_type(g, size, is_signed);
            value = mir_build_cast(g->mu, context, value);
         }

         if (mir_is_vector(g->mu, cur) && mir_is_vector(g->mu, value)) {
            mir_value_t left = vlog_widen_vector(g, cur, context);
            value = vlog_lower_vector_binary(g, op, left, value, context);
            break;
         }

         mir_type_t t_double = mir_double_type(g->mu);
         mir_value_t left = vlog_lower_cast(g, t_double, cur);
         mir_value_t right = vlog_lower_cast(g, t_double, value);

         switch (op) {
         case V_BINARY_PLUS:
            value = mir_build_add(g->mu, t_double, left, right);
            break;
         case V_BINARY_MINUS:
            value = mir_build_sub(g->mu, t_double, left, right);
            break;
         case V_BINARY_TIMES:
            value = mir_build_mul(g->mu, t_double, left, right);
            break;
         case V_BINARY_DIVIDE:
            value = mir_build_div(g->mu, t_double, left, right);
            break;
         default:
            CANNOT_HANDLE(v);
         }
      }
      break;
   }

   value = vlog_lower_cast(g, mir_get_type(g->mu, cur), value);
   vlog_assign_variable(g, target, value, NULL);

   ATRIM(g->saved, nsaved);
   return value;
}

static void vlog_describe_type(vlog_gen_t *g, vlog_shape_t shape,
                               vlog_node_t where, text_buf_t *tb);

static void vlog_describe_dynamic(vlog_gen_t *g, vlog_node_t dim,
                                  unsigned size, vlog_node_t where,
                                  text_buf_t *tb)
{
   // Description of a dynamic array without that of its elements

   if (dim == NULL || !vlog_is_assoc_dim(dim))
      tb_printf(tb, "q%u,", size);
   else {
      tb_printf(tb, "a%u,", size);
      if (vlog_has_type(dim)) {
         const vlog_shape_t key = { .decl = vlog_type(dim) };
         vlog_describe_type(g, key, where, tb);
      }
      else
         tb_append(tb, '*');
   }
}

static void vlog_describe_type(vlog_gen_t *g, vlog_shape_t shape,
                               vlog_node_t where, text_buf_t *tb)
{
   // Write a description of the type for the ARRAY_FORMAT operation

   if (vlog_shape_unpacked(shape) > 0) {
      const array_type_t type = vlog_shape_array(shape);

      array_info_t info;
      vlog_get_array_info(g, type.elem, &info);

      if (type.dynamic)
         vlog_describe_dynamic(g, type.dim, vlog_scalar_size(g, &info), where,
                               tb);
      else
         tb_printf(tb, "[%u,%u,", type.size,
                   info.nelems * vlog_scalar_size(g, &info));

      vlog_describe_type(g, type.elem, where, tb);
      return;
   }

   array_info_t info;
   vlog_get_array_info(g, shape, &info);

   vlog_node_t leaf = info.leaf;
   while (!info.part && vlog_kind(leaf) == V_DATA_TYPE && vlog_has_type(leaf)
          && vlog_ranges(leaf) == 0)
      leaf = vlog_type(leaf);

   switch (vlog_kind(leaf)) {
   case V_CLASS_DECL:
      // Only tells if there is an object, see 1800-2023 section 21.2.1.7
      tb_printf(tb, "o%s,", istr(vlog_ident(leaf)));
      return;

   case V_VIRTUAL_TYPE:
      tb_cat(tb, "ovirtual interface,");
      return;

   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         // Only the first member of a union is written
         const int ndecls =
            vlog_kind(leaf) == V_UNION_DECL ? 1 : vlog_decls(leaf);
         tb_append(tb, '{');
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(leaf, i);
            tb_printf(tb, "%u,%s,", vlog_member_offset(leaf, d),
                      istr(vlog_ident(d)));

            const vlog_shape_t member = { .decl = vlog_type(d) };
            vlog_describe_type(g, member, where, tb);
         }
         tb_append(tb, '}');
      }
      break;

   case V_ENUM_DECL:
      {
         const int ndecls = vlog_decls(leaf);
         tb_printf(tb, "e%u,", info.ti->size);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(leaf, i);
            number_t n = vlog_number(vlog_value(d));
            for (int j = info.ti->size - 1; j >= 0; j--)
               tb_append(tb, "01zx"[number_bit(n, j)]);
            tb_printf(tb, "%s,", istr(vlog_ident(d)));
         }
         tb_printf(tb, ";%c%u,", vlog_is_signed(leaf) ? 'i' : 'u',
                   info.ti->size);
      }
      break;

   case V_DATA_TYPE:
      switch (vlog_subkind(leaf)) {
      case DT_STRING:
         tb_append(tb, 's');
         return;
      case DT_REAL:
      case DT_REALTIME:
      case DT_SHORTREAL:
         tb_append(tb, 'r');
         return;
      case DT_LOGIC:
      case DT_IMPLICIT:
      case DT_INTEGER:
      case DT_TIME:
      case DT_BIT:
      case DT_BYTE:
      case DT_SHORTINT:
      case DT_INT:
      case DT_LONGINT:
         tb_printf(tb, "%c%u,",
                   mir_get_signed(g->mu, info.ti->type) ? 'i' : 'u',
                   info.ti->size);
         return;
      case DT_CHANDLE:
         tb_append(tb, 'h');
         return;
      case DT_PROCESS:
         tb_cat(tb, "oprocess,");
         return;
      default:
         break;
      }
      // Fall-through

   default:
      fatal_at(vlog_loc(where), "sorry, the format specifier '%%p' is not "
               "supported for this type");
   }
}

static bool vlog_describe_value(vlog_gen_t *g, vlog_node_t v, text_buf_t *tb)
{
   // Returns false if the expression does not have a declared type

   vlog_shape_t shape = {};

   switch (vlog_kind(v)) {
   case V_BIT_SELECT:
      if (!vlog_is_element(v))
         return false;
      // Fall-through
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_USER_FCALL:
   case V_CAST:
   case V_PATTERN_EXPR:
   case V_ARRAY_METHOD:
   case V_OP_ASSIGN:
      shape = vlog_shape_of(v);
      break;
   case V_METHOD_CALL:
      shape.decl = vlog_get_type(v);
      break;
   case V_COND_EXPR:
      return vlog_describe_value(g, vlog_left(v), tb);
   default:
      return false;
   }

   if (shape.decl == NULL || vlog_shape_unpacked(shape) > 0)
      return false;

   vlog_describe_type(g, shape, v, tb);
   return true;
}

static mir_value_t vlog_lower_format_pattern(vlog_gen_t *g, vlog_node_t v)
{
   // String with the value of an argument of the %p format specifier

   LOCAL_TEXT_BUF tb = tb_new();

   mir_type_t t_offset = mir_offset_type(g->mu);

   array_info_t info = { .nelems = 1 };
   mir_value_t value;

   if (vlog_is_dynamic(v) || vlog_is_array(v)) {
      const array_type_t type = vlog_array_type(v);
      vlog_check_array_type(v, &type);
      vlog_get_array_info(g, type.elem, &info);

      if (type.dynamic) {
         vlog_describe_dynamic(g, type.dim, vlog_scalar_size(g, &info), v,
                               tb);
         value = vlog_lower_dynamic(g, v, true);
         info.ti = vlog_handle_info(g);
         info.nelems = 1;
      }
      else {
         vlog_use_real_bits(g, &info);
         tb_printf(tb, "[%u,%u,", type.size, info.nelems * info.ti->size);
         value = vlog_lower_rvalue(g, v);
         info.nelems *= type.size;
      }

      vlog_describe_type(g, type.elem, v, tb);
   }
   else {
      value = vlog_lower_rvalue(g, v);

      if (vlog_is_string(v) || vlog_kind(v) == V_STRING) {
         value = vlog_lower_cast(g, mir_vstring_type(g->mu), value);
         tb_append(tb, 's');
      }
      else if (vlog_is_real(v))
         tb_append(tb, 'r');
      else if (!vlog_describe_value(g, v, tb))
         tb_printf(tb, "%c%u,", vlog_is_signed(v) ? 'i' : 'u',
                   mir_get_size(g->mu, mir_get_type(g->mu, value)));

      info.elem.decl = v;
   }

   mir_type_t type = mir_get_type(g->mu, value);
   mir_value_t ptr;
   unsigned size;
   if (info.nelems > 1) {
      size = info.ti->size;
      ptr = vlog_element_pointer(g, &info, value);
      type = info.ti->type;
   }
   else {
      size = mir_get_class(g->mu, type) == MIR_TYPE_REAL
         ? 64 : mir_get_size(g->mu, type);
      mir_value_t tmp = mir_add_var(g->mu, type, MIR_NULL_STAMP,
                                    ident_uniq("tmp"), MIR_VAR_TEMP);
      mir_build_store(g->mu, tmp, value);
      ptr = tmp;
   }

   const bool fourstate = mir_get_class(g->mu, type) == MIR_TYPE_VEC4;

   const int nwords = tb_len(tb) / 8 + 1;
   mir_value_t *words LOCAL = xmalloc_array(nwords, sizeof(mir_value_t));
   for (int i = 0; i < nwords; i++) {
      char chars[8] = {};
      if (tb_len(tb) > i * 8)
         memcpy(chars, tb_get(tb) + i * 8, MIN(8, tb_len(tb) - i * 8));

      int64_t word;
      memcpy(&word, chars, sizeof(word));
      words[i] = mir_const(g->mu, t_offset, word);
   }

   mir_type_t t_desc = mir_carray_type(g->mu, nwords, t_offset);
   mir_value_t desc = mir_const_array(g->mu, t_desc, words, nwords);

   return vlog_string_op(g, ARRAY_FORMAT, mir_vstring_type(g->mu), 3, ptr,
                         mir_const(g->mu, t_offset, size * 2 + fourstate),
                         mir_build_address_of(g->mu, desc));
}

static bool vlog_is_systf_object(vlog_gen_t *g, vlog_node_t v)
{
   const vlog_kind_t kind = vlog_kind(v);
   if (kind != V_REF && kind != V_HIER_REF)
      return false;
   else if (!vlog_has_ref(v))
      return false;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) == V_PORT_DECL && kind == V_REF)
      d = vlog_ref(d);

   switch (vlog_kind(d)) {
   case V_PORT_DECL:
   case V_NET_DECL:
      break;
   case V_VAR_DECL:
      if (vlog_is_handle_object(d))
         return false;
      break;
   default:
      return false;
   }

   if (kind == V_HIER_REF)
      return true;

   int hops;
   if (mir_is_null(mir_search_object(g->mu, d, &hops)))
      return vlog_is_package_var(d);
   else
      return hops > 0;
}

static mir_value_t vlog_lower_systf_context(vlog_gen_t *g)
{
   if (mir_get_parent(g->mu) == NULL) {
      mir_type_t t_context =
         mir_context_type(g->mu, well_known(W_NVC_VERILOG));
      return mir_build_null(g->mu, t_context);
   }
   else
      return mir_build_context_upref(g->mu, 1);
}

static bool vlog_is_systf_constant(vlog_node_t v)
{
   // These are read from the syntax tree by the VPI implementation
   switch (vlog_kind(v)) {
   case V_STRING:
   case V_NUMBER:
   case V_EMPTY:
   case V_REAL:
      return true;
   default:
      return false;
   }
}

static bool vlog_lower_systf_param(vlog_gen_t *g, vlog_node_t v,
                                   bool capture, mir_value_t args[2])
{
   if (vlog_is_systf_constant(v))
      return false;

   mir_type_t t_offset = mir_offset_type(g->mu);

   if (!capture && vlog_is_systf_object(g, v)) {
      vlog_select_t select = vlog_lower_select(g, v);
      if (mir_is_signal(g->mu, select.obj)) {
         args[0] = mir_const(g->mu, t_offset, VPI_ARG_SIGNAL);
         args[1] = select.obj;
         return true;
      }
   }

   if (vlog_is_dynamic(v) || vlog_holds_arrays(v))
      fatal_at(vlog_loc(v), "sorry, a dynamic array, a queue or a structure "
               "which has one as a member cannot be used here");

   if (!capture && vlog_kind(v) == V_BIT_SELECT && vlog_is_net(v)) {
      // The value of a net includes the strength
      vlog_select_t select = vlog_lower_select(g, v);
      if (select.size == 1 && mir_is_signal(g->mu, select.obj)) {
         mir_value_t in_range =
            mir_build_cmp(g->mu, MIR_CMP_NEQ, select.count,
                          mir_const(g->mu, t_offset, 0));
         mir_value_t offset =
            mir_build_select(g->mu, t_offset, in_range, select.dst_offset,
                             mir_const(g->mu, t_offset, 0));
         args[0] = mir_build_select(g->mu, t_offset, in_range,
                                    mir_const(g->mu, t_offset, VPI_ARG_SIGNAL),
                                    mir_const(g->mu, t_offset, VPI_ARG_RANGE));
         args[1] = mir_build_array_ref(g->mu, select.obj, offset);
         return true;
      }
   }

   // TODO: these should not be evaluated until vpi_get_value is called
   mir_value_t value = vlog_lower_rvalue(g, v);

   mir_type_t type = mir_get_type(g->mu, value);
   switch (mir_get_class(g->mu, type)) {
   case MIR_TYPE_VEC4:
      args[0] = mir_const(g->mu, t_offset, mir_get_size(g->mu, type));
      args[1] = value;
      return true;
   case MIR_TYPE_VEC2:
      {
         const int size = mir_get_size(g->mu, type);
         mir_type_t t_vec4 = mir_vec4_type(g->mu, size, false);
         args[0] = mir_const(g->mu, t_offset, size);
         args[1] = mir_build_cast(g->mu, t_vec4, value);
      }
      return true;
   case MIR_TYPE_REAL:
      args[0] = mir_const(g->mu, t_offset, VPI_ARG_REAL);
      args[1] = value;
      return true;
   default:
      fatal_at(vlog_loc(v), "sorry, this kind of system task argument is "
               "not supported");
   }
}

static bool vlog_is_systf_output(vlog_node_t v)
{
   // True for an expression that can be the target of an assignment

   switch (vlog_kind(v)) {
   case V_REF:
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
      return vlog_has_ref(v) && vlog_kind(vlog_ref(v)) == V_VAR_DECL;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      return vlog_is_systf_output(vlog_value(v));
   case V_CONCAT:
      {
         if (vlog_has_value(v))
            return false;

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            if (!vlog_is_systf_output(vlog_param(v, i)))
               return false;
         }

         return true;
      }
   default:
      return false;
   }
}

static void vlog_lower_systf_output(vlog_gen_t *g, vlog_node_t call,
                                    vlog_node_t target, mir_value_t args[2])
{
   // Assign the value written by a system task to an argument which is
   // not a whole variable: this is the old value if nothing was written

   mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(target));
   mir_type_t type = mir_get_type(g->mu, args[1]);
   mir_value_t value = mir_build_syscall(g->mu, vlog_ident(call), type,
                                         MIR_NULL_STAMP, locus, args, 2);

   if (vlog_is_string(target))
      value = mir_build_cast(g->mu, mir_vstring_type(g->mu), value);

   vlog_assign_variable(g, target, value, NULL);
}

static void vlog_find_local_cb(vlog_node_t v, void *context)
{
   captured_arg_t *ca = context;

   if (vlog_kind(v) != V_REF || !vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) == V_PORT_DECL)
      d = vlog_ref(d);

   // Variables of the calling process or task are not visible in the
   // function which makes the deferred call
   int hops;
   mir_value_t var = mir_search_object(ca->g->mu, d, &hops);
   if (mir_is_null(var))
      ca->found |= !vlog_is_package_var(d);
   else if (hops == 0)
      ca->found = true;
}

static bool vlog_is_captured_arg(vlog_gen_t *g, vlog_node_t call, int nth)
{
   // True if an argument must be evaluated before a deferred call

   if (nth == 0 && ident_starts_with(vlog_ident(call), ident_new("$f")))
      return true;   // File descriptor

   captured_arg_t ca = { .g = g };
   vlog_visit(vlog_param(call, nth), vlog_find_local_cb, &ca);
   return ca.found;
}

static void vlog_lower_deferred_tcall(mir_unit_t *mu, object_t *obj)
{
   vlog_node_t v = vlog_from_object(obj);
   assert(vlog_kind(v) == V_SYS_TCALL);

   vlog_gen_t g = {
      .mu       = mu,
      .mir      = mir_get_context(mu),
      .deferred = true,
   };

   mir_type_t t_offset = mir_offset_type(mu);
   mir_set_result(mu, t_offset);

   mir_type_t t_context = mir_context_type(mu, mir_get_parent(mu));
   mir_add_param(mu, t_context, MIR_NULL_STAMP, ident_new("context"));

   PUSH_DEBUG_INFO(mu, v);

   vlog_lower_sys_tfcall(&g, v);

   mir_build_return(mu, mir_const(mu, t_offset, 0));

   mir_optimise(mu, MIR_PASS_O1);
   vlog_lower_cleanup(&g);
}

static void vlog_lower_defer_group(vlog_gen_t *g, vlog_node_t v,
                                   mir_value_t context, mir_value_t args[3])
{
   mir_type_t t_offset = mir_offset_type(g->mu);

   args[1] = args[2] = mir_const(g->mu, t_offset, 0);

   ident_t parent = mir_get_parent(g->mu);

   if (g->deferred || parent == NULL) {
      args[0] = mir_const(g->mu, t_offset, VPI_ARG_NONE);
      return;
   }

   ident_t sym = ident_prefix(parent, ident_uniq("%s", istr(vlog_ident(v))),
                              '.');
   mir_defer(g->mir, sym, parent, MIR_UNIT_FUNCTION,
             vlog_lower_deferred_tcall, vlog_to_object(v));

   args[0] = mir_const(g->mu, t_offset, VPI_ARG_DEFER);
   args[1] = mir_build_closure(g->mu, sym, t_offset, &context, 1);
}

static mir_value_t vlog_lower_dynamic_query(vlog_gen_t *g, vlog_node_t v)
{
   // Array query function for a dynamic array: the left bound is always
   // zero and the right bound of an empty array is -1

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_int = mir_int_type(g->mu, INT32_MIN, INT32_MAX);
   mir_type_t t_integer = mir_vec4_type(g->mu, 32, true);

   vlog_node_t arg = vlog_param(v, 0);
   mir_value_t len = vlog_array_count(g, vlog_lower_dynamic(g, arg, true));

   mir_value_t result;
   switch (vlog_subkind(v)) {
   case V_SYSTF_BITS:
      {
         array_info_t info;
         vlog_get_array_info(g, vlog_array_type(arg).elem, &info);

         if (info.leaf == NULL || vlog_has_handles(info.leaf)
             || mir_is_string(g->mu, info.ti->type))
            fatal_at(vlog_loc(arg), "sorry, the number of bits of an array "
                     "whose elements have different sizes is not supported");

         unsigned size = info.ti->size;
         if (vlog_is_real(info.leaf))
            size = vlog_is_short_type(info.leaf) ? 32 : 64;

         mir_value_t scale =
            mir_const(g->mu, t_offset, (int64_t)info.nelems * size);
         result = mir_build_mul(g->mu, t_offset, len, scale);
      }
      break;
   case V_SYSTF_SIZE:
      result = len;
      break;
   case V_SYSTF_RIGHT:
   case V_SYSTF_HIGH:
      result = mir_build_sub(g->mu, t_offset, len,
                             mir_const(g->mu, t_offset, 1));
      break;
   case V_SYSTF_LEFT:
   case V_SYSTF_LOW:
      result = mir_const(g->mu, t_offset, 0);
      break;
   case V_SYSTF_INCREMENT:
      result = mir_const(g->mu, t_offset, -1);
      break;
   default:
      should_not_reach_here();
   }

   // The result may be negative
   return mir_build_cast(g->mu, t_integer,
                         mir_build_cast(g->mu, t_int, result));
}

static mir_value_t vlog_lower_sys_tfcall(vlog_gen_t *g, vlog_node_t v)
{
   if (vlog_subkind(v) == V_SYSTF_ASSERT_CONTROL)
      return vlog_string_op(g, SVA_CONTROL, mir_offset_type(g->mu), 1,
                            mir_build_debug_locus(g->mu, vlog_to_object(v)));

   const int nparams = vlog_params(v);
   mir_value_t *args LOCAL =
      xmalloc_array((nparams + 1) * 3 + VPI_ARG_FIRST, sizeof(mir_value_t));
   mir_value_t (*outputs)[2] LOCAL =
      xcalloc_array(nparams + 1, 2 * sizeof(mir_value_t));
   ident_t name = vlog_ident(v);
   mir_type_t t_offset = mir_offset_type(g->mu);

   int actual = 0;
   args[actual++] = vlog_lower_systf_context(g);

   const bool defer = vpi_get_defer(name) != VPI_DEFER_NONE;
   if (defer) {
      vlog_lower_defer_group(g, v, args[0], args + actual);
      actual += 3;
   }

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);

      if (defer && !vlog_is_systf_constant(p)
          && vlog_is_captured_arg(g, v, i) == g->deferred) {
         args[actual++] = mir_const(g->mu, t_offset, VPI_ARG_NONE);
         args[actual++] = mir_const(g->mu, t_offset, 0);
         args[actual++] = mir_const(g->mu, t_offset, 0);
         continue;
      }

      mir_value_t group[2];
      if (!vlog_lower_systf_param(g, p, defer && !g->deferred, group))
         continue;

      args[actual++] = group[0];
      args[actual++] = group[1];

      mir_type_t type = mir_get_type(g->mu, group[1]);
      if (mir_get_class(g->mu, type) == MIR_TYPE_REAL)
         args[actual++] = mir_const(g->mu, t_offset, 0);   // Padding

      if (!mir_is_signal(g->mu, group[1]) && vpi_is_output_arg(name, i)
          && vlog_is_systf_output(p)) {
         outputs[i][0] = group[0];
         outputs[i][1] = group[1];
      }
   }

   mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(v));

   mir_type_t type = MIR_NULL_TYPE;
   if (vlog_kind(v) == V_SYS_FCALL && vlog_is_string(v))
      type = mir_vstring_type(g->mu);
   else if (vlog_kind(v) == V_SYS_FCALL) {
      switch (vpi_func_type(name)) {
      case vpiRealFunc:
         type = mir_double_type(g->mu);
         break;
      case vpiTimeFunc:
         type = mir_vec2_type(g->mu, 64, false);
         break;
      case vpiSizedFunc:
         type = mir_vec4_type(g->mu, vpi_func_size(name), false);
         break;
      case vpiSizedSignedFunc:
         type = mir_vec4_type(g->mu, vpi_func_size(name), true);
         break;
      default:
         warn_at(vlog_loc(v), "result type of system function %pQ is "
                 "not known", name);
         // Fall-through
      case vpiIntFunc:
         type = mir_vec4_type(g->mu, 32, true);
         break;
      }
   }

   mir_value_t result = mir_build_syscall(g->mu, name, type,
                                          MIR_NULL_STAMP, locus, args, actual);
   mir_build_consume(g->mu, result);

   for (int i = 0; i < nparams; i++) {
      if (!mir_is_null(outputs[i][1]))
         vlog_lower_systf_output(g, v, vlog_param(v, i), outputs[i]);
   }

   return result;
}

static mir_value_t vlog_lower_class_cast(vlog_gen_t *g, vlog_node_t target,
                                         vlog_node_t class, mir_value_t value)
{
   // See 1800-2023 section 8.16

   mir_type_t t_int = mir_vec2_type(g->mu, 32, true);
   mir_type_t t_handle = vlog_handle_type(g);
   mir_type_t t_bool = mir_bool_type(g->mu);

   mir_value_t handle = mir_build_cast(g->mu, t_handle, value);
   mir_value_t valid_var = mir_add_var(g->mu, t_bool, MIR_NULL_STAMP,
                                       ident_uniq("valid"), MIR_VAR_TEMP);
   mir_build_store(g->mu, valid_var, mir_const(g->mu, t_bool, 1));

   mir_block_t test_bb = mir_add_block(g->mu);
   mir_block_t depth_bb = mir_add_block(g->mu);
   mir_block_t fail_bb = mir_add_block(g->mu);
   mir_block_t assign_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);

   mir_build_cond(g->mu, vlog_lower_test(g, handle), test_bb, assign_bb);

   mir_set_cursor(g->mu, test_bb, MIR_APPEND);

   const unsigned depth = vlog_class_depth(class);
   mir_value_t context = vlog_class_pointer(g, class, handle, NULL);
   mir_value_t table = vlog_object_table(g, class, context);

   mir_value_t actual = vlog_table_entry(g, table, 0);
   mir_value_t deep =
      mir_build_binary(g->mu, MIR_VEC_GEQ, t_handle, actual,
                       mir_const_vec(g->mu, t_handle, depth, 0));
   mir_build_cond(g->mu, vlog_lower_test(g, deep), depth_bb, fail_bb);

   mir_set_cursor(g->mu, depth_bb, MIR_APPEND);

   mir_value_t entry = vlog_table_entry(g, table, 1 + 3 * depth);
   mir_value_t same =
      mir_build_binary(g->mu, MIR_VEC_LOG_EQ, t_handle, entry,
                       vlog_class_table(g, class));
   mir_build_cond(g->mu, vlog_lower_test(g, same), assign_bb, fail_bb);

   mir_set_cursor(g->mu, fail_bb, MIR_APPEND);
   mir_build_store(g->mu, valid_var, mir_const(g->mu, t_bool, 0));
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, assign_bb, MIR_APPEND);
   vlog_assign_variable(g, target, handle, NULL);
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);

   return mir_build_select(g->mu, t_int, mir_build_load(g->mu, valid_var),
                           mir_const_vec(g->mu, t_int, 1, 0),
                           mir_const_vec(g->mu, t_int, 0, 0));
}

static mir_value_t vlog_lower_cast_call(vlog_gen_t *g, vlog_node_t v)
{
   // Assign the value if it is valid for the type of the target, see
   // 1800-2023 section 6.24.2

   vlog_node_t target = vlog_param(v, 0);
   mir_type_t t_int = mir_vec2_type(g->mu, 32, true);

   mir_value_t value = vlog_lower_rvalue(g, vlog_param(v, 1));

   vlog_node_t type = vlog_value_type(target);
   if (type != NULL && vlog_kind(type) == V_CLASS_DECL)
      return vlog_lower_class_cast(g, target, type, value);
   else if (type == NULL || vlog_kind(type) != V_ENUM_DECL) {
      vlog_assign_variable(g, target, value, NULL);
      return mir_const_vec(g->mu, t_int, 1, 0);
   }

   // The full value is compared with the members
   const type_info_t *ti = vlog_type_info(g, type);
   mir_type_t t_cmp = mir_get_type(g->mu, value);
   if (mir_get_class(g->mu, t_cmp) == MIR_TYPE_REAL
       || mir_is_string(g->mu, t_cmp)) {
      t_cmp = ti->type;
      value = vlog_lower_cast(g, t_cmp, value);
   }

   const unsigned size = MAX(mir_get_size(g->mu, t_cmp), ti->size);
   const bool issigned = mir_get_signed(g->mu, t_cmp)
      && mir_get_signed(g->mu, ti->type);
   t_cmp = mir_vec4_type(g->mu, size, issigned);

   mir_value_t wide = vlog_lower_cast(g, t_cmp, value);

   mir_value_t valid = mir_const(g->mu, mir_bool_type(g->mu), 0);

   const int ndecls = vlog_decls(type);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(type, i);
      mir_value_t key = vlog_lower_as_type(g, vlog_value(d), ti->type);
      mir_value_t eq = mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_cmp, wide,
                                        vlog_lower_cast(g, t_cmp, key));
      valid = mir_build_or(g->mu, valid, vlog_lower_test(g, eq));
   }

   mir_block_t then_bb = mir_add_block(g->mu);
   mir_block_t skip_bb = mir_add_block(g->mu);

   mir_build_cond(g->mu, valid, then_bb, skip_bb);

   mir_set_cursor(g->mu, then_bb, MIR_APPEND);
   vlog_assign_variable(g, target, vlog_lower_cast(g, ti->type, value), NULL);
   mir_build_jump(g->mu, skip_bb);

   mir_set_cursor(g->mu, skip_bb, MIR_APPEND);

   return mir_build_select(g->mu, t_int, valid,
                           mir_const_vec(g->mu, t_int, 1, 0),
                           mir_const_vec(g->mu, t_int, 0, 0));
}

static mir_value_t vlog_lower_sys_fcall(vlog_gen_t *g, vlog_node_t v)
{
   const vlog_systf_t subk = vlog_subkind(v);
   switch (subk) {
   case V_SYSTF_SIGNED:
   case V_SYSTF_UNSIGNED:
      {
         mir_value_t arg = vlog_lower_rvalue(g, vlog_param(v, 0));
         mir_type_t arg_type = mir_get_type(g->mu, arg), type;
         switch (mir_get_class(g->mu, arg_type)) {
         case MIR_TYPE_VEC2:
            type = mir_vec2_type(g->mu, mir_get_size(g->mu, arg_type),
                                 subk == V_SYSTF_SIGNED);
            break;
         case MIR_TYPE_VEC4:
            type = mir_vec4_type(g->mu, mir_get_size(g->mu, arg_type),
                                 subk == V_SYSTF_SIGNED);
            break;
         default:
            type = arg_type;
            break;
         }

         return mir_build_cast(g->mu, type, arg);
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
   case V_SYSTF_TYPE_MATCH:
      {
         // The argument is never evaluated
         mir_type_t t_integer = mir_vec4_type(g->mu, 32, true);

         int64_t result, nth;
         if (vlog_type_query(v, &result))
            return mir_const_vec(g->mu, t_integer, result & UINT32_MAX, 0);
         else if (subk == V_SYSTF_BITS && vlog_is_string(vlog_param(v, 0))) {
            mir_value_t str = vlog_lower_string(g, vlog_param(v, 0));
            mir_value_t len =
               vlog_string_op(g, VSTRING_LEN, t_integer, 1, str);
            return mir_build_binary(g->mu, MIR_VEC_MUL, t_integer, len,
                                    mir_const_vec(g->mu, t_integer, 8, 0));
         }
         else if (vlog_params(v) == 1 && !is_data_type(vlog_param(v, 0))
                  && vlog_is_string(vlog_param(v, 0))) {
            mir_value_t str = vlog_lower_string(g, vlog_param(v, 0));
            mir_value_t len =
               vlog_string_op(g, VSTRING_LEN, t_integer, 1, str);
            if (subk == V_SYSTF_SIZE)
               return len;
            else
               return mir_build_binary(g->mu, MIR_VEC_SUB, t_integer, len,
                                       mir_const_vec(g->mu, t_integer, 1, 0));
         }
         else if (vlog_is_dynamic(vlog_param(v, 0))
                  && (vlog_params(v) == 1
                      || (vlog_get_const(vlog_param(v, 1), &nth)
                          && nth == 1)))
            return vlog_lower_dynamic_query(g, v);
         else if (subk == V_SYSTF_BITS)
            fatal_at(vlog_loc(v), "cannot determine size of argument to %pQ",
                     vlog_ident(v));
         else if (vlog_params(v) > 1
                  && !vlog_get_const(vlog_param(v, 1), &nth))
            fatal_at(vlog_loc(vlog_param(v, 1)), "sorry, the dimension must "
                     "be a constant");
         else if (vlog_params(v) > 1 && nth > 1) {
            const vlog_shape_t shape = vlog_shape_of(vlog_param(v, 0));
            vlog_node_t dim = NULL;
            if (shape.decl != NULL && vlog_has_dynamic_dims(shape.decl)
                && nth <= vlog_shape_unpacked(shape))
               dim = vlog_shape_dim(shape, nth - 1);

            if (dim != NULL && vlog_is_dynamic_dim(dim))
               fatal_at(vlog_loc(v), "the size of dimension %"PRIi64" may be "
                        "different for each element of the array", nth);
         }

         return vlog_lower_x(g, t_integer);   // No such dimension
      }
   case V_SYSTF_TYPENAME:
      fatal_at(vlog_loc(v), "sorry, $typename is not supported for this "
               "expression");
   case V_SYSTF_CAST:
      return vlog_lower_cast_call(g, v);
   case V_SYSTF_ONEHOT:
   case V_SYSTF_ONEHOT0:
      {
         mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);

         const unsigned size = vlog_width(vlog_param(v, 0));
         if (size > 64)
            return mir_build_cast(g->mu, t_logic, vlog_lower_sys_tfcall(g, v));

         // Bits that are X or Z do not count as one so are cleared with a
         // conversion to a two-state type
         mir_value_t arg = vlog_lower_rvalue(g, vlog_param(v, 0));
         mir_type_t t_bits = mir_vec2_type(g->mu, size, false);
         mir_type_t type = mir_vec4_type(g->mu, size, false);

         mir_value_t bits = mir_build_cast(g->mu, t_bits, arg);
         bits = mir_build_cast(g->mu, type, bits);

         mir_value_t zero = mir_const_vec(g->mu, type, 0, 0);
         mir_value_t one = mir_const_vec(g->mu, type, 1, 0);

         // Clear the lowest bit that is one
         mir_value_t minus1 =
            mir_build_binary(g->mu, MIR_VEC_SUB, type, bits, one);
         mir_value_t rest =
            mir_build_binary(g->mu, MIR_VEC_BIT_AND, type, bits, minus1);
         mir_value_t result =
            mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, rest, zero);

         if (subk == V_SYSTF_ONEHOT) {
            mir_value_t any =
               mir_build_binary(g->mu, MIR_VEC_CASE_NEQ, type, bits, zero);
            result = mir_build_binary(g->mu, MIR_VEC_BIT_AND, t_logic,
                                      result, any);
         }

         return result;
      }
   case V_SYSTF_ISUNKNOWN:
      {
         // True if any bit is X or Z which is when the reduction XOR
         // of the argument is X
         mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
         mir_value_t arg = vlog_lower_rvalue(g, vlog_param(v, 0));
         mir_type_t type = mir_get_type(g->mu, arg);
         if (mir_get_class(g->mu, type) != MIR_TYPE_VEC4)
            return mir_const_vec(g->mu, t_logic, 0, 0);

         mir_value_t xor = mir_build_unary(g->mu, MIR_VEC_BIT_XOR, type, arg);
         mir_value_t x = mir_const_vec(g->mu, t_logic, 1, 1);
         return mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_logic, xor, x);
      }
   default:
      return vlog_lower_sys_tfcall(g, v);
   }
}

static mir_value_t vlog_sampled_data(vlog_gen_t *g, const vlog_select_t *select,
                                     mir_value_t data)
{
   if (!g->sampled || !mir_is_signal(g->mu, select->obj))
      return data;

   return vlog_string_op(g, SVA_SAMPLE, mir_get_type(g->mu, data), 3,
                         select->obj, data, select->count);
}

static mir_value_t vlog_lower_full_select(vlog_gen_t *g,
                                          const vlog_select_t *select)
{
   const bool is_table = vlog_is_table(g, select->obj);
   if (is_table || mir_is_signal(g->mu, select->obj)) {
      mir_value_t data = select->obj;
      if (!is_table)
         data = mir_build_resolved(g->mu, select->obj);

      mir_value_t ptr = mir_build_array_ref(g->mu, data, select->dst_offset);
      ptr = vlog_sampled_data(g, select, ptr);

      switch (mir_get_class(g->mu, select->type)) {
      case MIR_TYPE_VEC2:
      case MIR_TYPE_VEC4:
         if (mir_get_size(g->mu, select->type) == 1) {
            mir_value_t val = mir_build_load(g->mu, ptr);
            return mir_build_pack(g->mu, select->type, val);
         }
         else
            return mir_build_pack(g->mu, select->type, ptr);
      case MIR_TYPE_REAL:
         return mir_build_load(g->mu, ptr);
      default:
         should_not_reach_here();
      }
   }
   else {
      mir_value_t data = vlog_load_object(g, select);

      switch (mir_get_class(g->mu, select->type)) {
      case MIR_TYPE_VEC2:
      case MIR_TYPE_VEC4:
         return mir_build_extract(g->mu, select->type, data,
                                  select->dst_offset);
      case MIR_TYPE_REAL:
         return data;
      default:
         should_not_reach_here();
      }
   }
}

static mir_value_t vlog_lower_partial_select(vlog_gen_t *g,
                                             const vlog_select_t *select,
                                             bool twostate)
{
   mir_type_t t_elem = mir_logic_type(g->mu);
   mir_value_t src;
   const bool is_table = vlog_is_table(g, select->obj);
   if (is_table || mir_is_signal(g->mu, select->obj)) {
      mir_value_t data = select->obj;
      if (!is_table)
         data = mir_build_resolved(g->mu, select->obj);

      src = mir_build_array_ref(g->mu, data, select->dst_offset);
      src = vlog_sampled_data(g, select, src);
      t_elem = mir_get_elem(g->mu, mir_get_type(g->mu, src));
   }
   else {
      mir_value_t data = vlog_load_object(g, select);

      assert(mir_is_vector(g->mu, data));

      const unsigned size = mir_get_size(g->mu, mir_get_type(g->mu, data));
      mir_type_t t_src_array = mir_carray_type(g->mu, size, t_elem);
      mir_value_t src_tmp = mir_add_var(g->mu, t_src_array, MIR_NULL_STAMP,
                                        ident_uniq("tmp"), MIR_VAR_TEMP);

      mir_build_unpack(g->mu, data, 0, src_tmp);
      src = mir_build_array_ref(g->mu, src_tmp, select->dst_offset);
   }

   mir_type_t t_array = mir_carray_type(g->mu, select->size, t_elem);
   mir_value_t tmp = mir_add_var(g->mu, t_array, MIR_NULL_STAMP,
                                 ident_uniq("tmp"), MIR_VAR_TEMP);

   // Bits outside the bounds are X, or zero for a two-state variable
   mir_value_t outside;
   if (twostate)
      outside = vlog_lower_zero(g, select->type);
   else
      outside = vlog_lower_x(g, select->type);

   mir_build_unpack(g->mu, outside, 0, tmp);

   mir_value_t dst = mir_build_array_ref(g->mu, tmp, select->src_offset);
   mir_build_copy(g->mu, dst, src, select->count);

   return mir_build_pack(g->mu, select->type, tmp);
}

static mir_value_t vlog_lower_cond_arm(vlog_gen_t *g, vlog_node_t v,
                                       mir_type_t type, bool is_signed,
                                       mir_value_t cond, bool is_left)
{
   // The arm that is not selected must not be evaluated if it can have
   // side effects such as calling a recursive function

   const mir_class_t class = mir_get_class(g->mu, type);
   const bool guard = vlog_has_side_effects(v)
      && (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4
          || class == MIR_TYPE_REAL);

   mir_block_t guard_bb = MIR_NULL_BLOCK, skip_bb = MIR_NULL_BLOCK;
   mir_value_t var = MIR_NULL_VALUE;
   if (guard) {
      guard_bb = mir_add_block(g->mu);
      skip_bb = mir_add_block(g->mu);

      // TODO: use a phi
      var = mir_add_var(g->mu, type, MIR_NULL_STAMP, ident_uniq("arm"),
                        MIR_VAR_TEMP);
      mir_build_store(g->mu, var, vlog_lower_zero(g, type));

      mir_value_t skip = cond;
      if (is_left && mir_is_vector(g->mu, cond))
         skip = mir_build_unary(g->mu, MIR_VEC_LOG_NOT,
                                mir_get_type(g->mu, cond), cond);
      else if (is_left)
         skip = mir_build_not(g->mu, cond);

      mir_build_cond(g->mu, vlog_lower_test(g, skip), skip_bb, guard_bb);

      mir_set_cursor(g->mu, guard_bb, MIR_APPEND);
   }

   mir_value_t value = vlog_lower_with_context(g, v, type);

   if (!is_signed)
      value = vlog_cast_unsigned(g, value);

   value = vlog_lower_cast(g, type, value);

   if (!guard)
      return value;

   mir_build_store(g->mu, var, value);
   mir_build_jump(g->mu, skip_bb);

   mir_set_cursor(g->mu, skip_bb, MIR_APPEND);

   return mir_build_load(g->mu, var);
}

static mir_value_t vlog_lower_array_holder(vlog_gen_t *g, vlog_node_t v,
                                           const vlog_select_t *select)
{
   // Value of a structure or an array of fixed size which has dynamic
   // arrays inside

   if (vlog_kind(v) == V_PART_SELECT)
      fatal_at(vlog_loc(v), "sorry, a slice of an array of dynamic arrays or "
               "queues is not supported");

   mir_value_t valid = vlog_select_valid(g, select);

   vlog_select_t part = *select;
   part.dst_offset = vlog_handle_offset(g, select);

   mir_value_t value = vlog_lower_full_select(g, &part);

   if (!mir_is_null(valid)) {
      mir_type_t type = mir_get_type(g->mu, value);
      mir_value_t def;

      array_info_t info;
      vlog_get_array_info(g, vlog_shape_of(v), &info);

      if (info.leaf == NULL)
         def = vlog_lower_zero(g, type);
      else {
         def = vlog_lower_type_default(g, info.leaf);
         def = vlog_repeat_vector(g, type, def, info.nelems);
      }

      value = mir_build_select(g->mu, type, valid, value,
                               vlog_lower_cast(g, type, def));
   }

   return vlog_share_value(g, vlog_shape_of(v), value);
}

static mir_value_t vlog_lower_rvalue_select(vlog_gen_t *g, vlog_node_t v)
{
   if (vlog_is_string_char(v))
      fatal_at(vlog_loc(v), "sorry, selecting a character of a string with a "
               "hierarchical name is not supported");

   // This is only known here for an object in another instance
   if (vlog_is_dynamic(v))
      fatal_at(vlog_loc(v), "sorry, a dynamic array cannot be used as a whole "
               "here");

   vlog_select_t select = vlog_lower_select(g, v);

   if (vlog_holds_arrays(v))
      return vlog_lower_array_holder(g, v, &select);

   int64_t dst_count_const;
   if (mir_get_const(g->mu, select.count, &dst_count_const)) {
      if (dst_count_const == select.size) {
         mir_value_t value = vlog_lower_full_select(g, &select);
         if (vlog_is_string(v))
            return mir_build_cast(g->mu, mir_vstring_type(g->mu), value);
         else if (vlog_is_real_element(v) && mir_is_vector(g->mu, value))
            return vlog_bits_to_real(g, value);
         else if (vlog_kind(v) != V_MEMBER_REF || vlog_is_class_member(v))
            return value;

         // A two-state member of a four-state struct is converted
         const type_info_t *ti = vlog_decl_info(g, vlog_ref(v));
         return vlog_lower_cast(g, ti->type, value);
      }
      else if (dst_count_const == 0 && vlog_is_real_element(v))
         return mir_const_real(g->mu, mir_double_type(g->mu), 0.0);
      else if (dst_count_const == 0 && vlog_is_twostate(g, v))
         return vlog_lower_zero(g, select.type);
      else if (dst_count_const == 0)
         return vlog_lower_x(g, select.type);
   }

   mir_value_t value =
      vlog_lower_partial_select(g, &select, vlog_is_twostate(g, v));

   if (vlog_is_string(v))
      return mir_build_cast(g->mu, mir_vstring_type(g->mu), value);
   else if (vlog_is_real_element(v))
      return vlog_bits_to_real(g, value);

   return value;
}

static ident_t vlog_scope_name(vlog_node_t d)
{
   // Name of the unit that contains a class or method

   if (vlog_flags(d) & VLOG_F_PACKAGE)
      return vlog_package_unit(vlog_package_of(d));
   else
      return vlog_ident2(d);
}

static mir_value_t vlog_scope_context(vlog_gen_t *g, vlog_node_t d)
{
   // Context of the unit that contains a class or method

   ident_t name = vlog_scope_name(d);
   if (mir_get_name(g->mu, MIR_NULL_VALUE) == name)
      return mir_build_context_upref(g->mu, 0);

   const int hops = mir_find_parent(g->mu, name);
   if (hops > 0)
      return mir_build_context_upref(g->mu, hops);
   else if (vlog_flags(d) & VLOG_F_PACKAGE)
      return mir_build_link_package(g->mu, name);
   else
      return mir_build_context_upref(g->mu, 0);
}

static mir_value_t vlog_context_for_call(vlog_gen_t *g, vlog_node_t v)
{
   if (mir_get_kind(g->mu) == MIR_UNIT_THUNK || g->constfunc)
      return MIR_NULL_VALUE;
   else if (vlog_has_value(v)) {
      // Hierarchical call: the context is that of the instance which
      // declares the task or function
      ident_t parent = vlog_ident2(vlog_ref(v));
      mir_type_t t_context = mir_context_type(g->mu, parent);

      mir_value_t ptr = vlog_bind_hier_ref(g, vlog_value(v), t_context,
                                           MIR_NULL_STAMP);
      return mir_build_load(g->mu, ptr);
   }
   else if (vlog_flags(vlog_ref(v)) & VLOG_F_METHOD)
      return vlog_scope_context(g, vlog_ref(v));

   // The call may be in a generate block nested inside the scope that
   // declares the task or function or in the initial value of a variable
   // in that scope
   const int hops = mir_find_parent(g->mu, vlog_ident2(vlog_ref(v)));
   const int min = mir_get_kind(g->mu) == MIR_UNIT_INSTANCE ? 0 : 1;
   return mir_build_context_upref(g->mu, MAX(hops, min));
}

static mir_value_t vlog_lower_string_part(vlog_gen_t *g, vlog_node_t v,
                                          mir_type_t type)
{
   // Value of a string which is part of a structure or array

   return mir_build_cast(g->mu, type, vlog_lower_string(g, v));
}

static bool vlog_is_whole_default(vlog_node_t dt, int skip, vlog_node_t def)
{
   // The default value is not applied to each member or element if it has
   // the type of the whole structure or array

   switch (vlog_kind(def)) {
   case V_PATTERN_EXPR:
      break;
   case V_REF:
   case V_HIER_REF:
   case V_MEMBER_REF:
   case V_BIT_SELECT:
   case V_USER_FCALL:
   case V_CAST:
      break;
   default:
      return false;
   }

   const int ndims =
      vlog_kind(dt) == V_DATA_TYPE ? vlog_unpacked_dims(dt) - skip : 0;
   if (ndims > 0 && vlog_kind(def) != V_PATTERN_EXPR) {
      const vlog_shape_t shape = vlog_shape_of(def);
      if (shape.decl != NULL && !vlog_has_dynamic_dims(shape.decl)
          && vlog_shape_unpacked(shape) == ndims) {
         for (int i = 0; i < ndims; i++) {
            if (vlog_size(vlog_shape_dim(shape, i))
                != vlog_size(vlog_range(dt, skip + i)))
               return false;
         }

         return true;
      }
   }

   vlog_node_t type = vlog_get_type(def);
   if (type == NULL)
      return false;

   type = vlog_get_type(type);

   if (vlog_kind(dt) != V_DATA_TYPE)
      return type == dt;
   else if (vlog_kind(type) != V_DATA_TYPE)
      return false;

   vlog_node_t elem = vlog_has_type(dt) ? vlog_get_type(vlog_type(dt)) : NULL;
   vlog_node_t type_elem =
      vlog_has_type(type) ? vlog_get_type(vlog_type(type)) : NULL;
   if (elem != type_elem)
      return false;

   const int nranges = vlog_ranges(type);
   if (nranges != vlog_ranges(dt) - skip || nranges + (elem != NULL) < 2)
      return false;

   for (int i = 0; i < nranges; i++) {
      if (vlog_size(vlog_range(type, i)) != vlog_size(vlog_range(dt, skip + i)))
         return false;
   }

   return true;
}

static mir_value_t vlog_lower_pattern_value(vlog_gen_t *g, vlog_node_t v,
                                            vlog_node_t dt, mir_type_t type)
{
   // Value for one element of an array or structure

   if (mir_get_size(g->mu, type) == 64 && vlog_is_real(dt)
       && !vlog_is_array(v)) {
      const type_info_t *ti = vlog_real_bits_info(g, vlog_is_short_type(dt));
      return mir_build_cast(g->mu, type, vlog_lower_as_object(g, v, ti));
   }
   else
      return vlog_lower_as_type(g, v, type);
}

static mir_value_t vlog_lower_type_key(vlog_gen_t *g, vlog_node_t item,
                                       mir_type_t type)
{
   // Value of a member or element with the data type which is the key

   vlog_node_t dt = vlog_get_type(vlog_left(item));

   if (vlog_kind(dt) == V_DATA_TYPE && vlog_subkind(dt) == DT_STRING
       && vlog_unpacked_dims(dt) == 0)
      return vlog_lower_string_part(g, vlog_right(item), type);
   else
      return vlog_lower_pattern_value(g, vlog_right(item), dt, type);
}

static mir_value_t vlog_lower_pattern_fill(vlog_gen_t *g, vlog_node_t dt,
                                           int skip, mir_type_t type,
                                           vlog_node_t pattern,
                                           vlog_node_t def)
{
   // Apply the default value and those for a data type to each member of a
   // nested structure or each element of an array, see 1800-2023
   // section 10.9

   vlog_node_t item = vlog_find_type_key(pattern, dt, skip);

   if (vlog_has_dynamic_dims(dt)) {
      vlog_node_t value = item != NULL ? vlog_right(item) : def;
      const vlog_shape_t shape = { .decl = dt, .skip = skip };
      if (value == NULL || !vlog_shape_dynamic(shape)
          || !(vlog_is_dynamic(value) || vlog_is_array(value)))
         fatal_at(vlog_loc(pattern), "sorry, a dynamic array or queue which "
                  "is a member or an element must have a value in this "
                  "assignment pattern");

      const array_type_t to = vlog_shape_array(shape);
      return vlog_lower_to_array(g, &to, value, false);
   }

   dt = vlog_get_type(dt);

   if (item != NULL)
      return vlog_lower_type_key(g, item, type);
   else if (def == NULL)
      ;
   else if (mir_get_size(g->mu, type) == 32 && vlog_kind(dt) == V_DATA_TYPE
       && vlog_subkind(dt) == DT_STRING)
      return vlog_lower_string_part(g, def, type);
   else if (vlog_is_whole_default(dt, skip, def))
      return vlog_lower_as_type(g, def, type);

   if (vlog_kind(dt) == V_DATA_TYPE && vlog_unpacked_dims(dt) > skip) {
      const int nunpacked = vlog_unpacked_dims(dt);
      const vlog_shape_t shape =
         def != NULL ? vlog_shape_of(def) : (vlog_shape_t){};
      const bool is_row = shape.decl != NULL && vlog_shape_unpacked(shape) > 0;
      const int next =
         is_row || vlog_has_type_keys(pattern) ? skip + 1 : nunpacked;
      unsigned count = 1;
      for (int i = skip; i < next; i++)
         count *= vlog_size(vlog_range(dt, i));

      const unsigned size = mir_get_size(g->mu, type) / count;
      mir_type_t t_elem = vlog_slice_type(g, type, size, false);
      mir_value_t elem =
         vlog_lower_pattern_fill(g, dt, next, t_elem, pattern, def);
      return vlog_repeat_vector(g, type, elem, count);
   }

   const bool is_struct = vlog_kind(dt) == V_STRUCT_DECL;
   int nelems = 0;
   if (is_struct)
      nelems = vlog_decls(dt);
   else if (vlog_kind(dt) == V_DATA_TYPE
            && vlog_ranges(dt) - skip + vlog_has_type(dt) > 1)
      nelems = vlog_size(vlog_range(dt, skip));
   else if (vlog_kind(dt) == V_DATA_TYPE && vlog_has_type(dt))
      return vlog_lower_pattern_fill(g, vlog_type(dt), 0, type, pattern, def);
   else if (def == NULL)
      fatal_at(vlog_loc(pattern), "missing value in assignment pattern and "
               "there is no default");
   else
      return vlog_lower_pattern_value(g, def, dt, type);

   mir_type_t t_offset = mir_offset_type(g->mu);
   const int width = mir_get_size(g->mu, type);
   mir_value_t result = vlog_lower_x(g, type);

   for (int i = 0; i < nelems; i++) {
      vlog_node_t elem = is_struct ? vlog_decl(dt, i) : dt;
      const int size = is_struct
         ? vlog_element_info(g, vlog_type(elem))->size : width / nelems;
      const int offset =
         is_struct ? vlog_member_offset(dt, elem) : i * size;

      mir_type_t t_part = vlog_slice_type(g, type, size, false);
      mir_value_t part =
         vlog_lower_pattern_fill(g, elem, is_struct ? 0 : skip + 1,
                                 t_part, pattern, def);
      result = mir_build_insert(g->mu, part, result,
                                mir_const(g->mu, t_offset, offset));
   }

   return result;
}

static vlog_node_t vlog_pattern_elem(vlog_node_t v, const unsigned *keys,
                                     unsigned nth, vlog_node_t def)
{
   const int nparams = vlog_params(v);

   if (vlog_has_value(v))
      return vlog_right(vlog_param(v, nth % nparams));   // Replicated

   for (int i = 0; i < nparams; i++) {
      if (keys[i] == nth)
         return vlog_right(vlog_param(v, i));
   }

   if (def == NULL && !vlog_has_type_keys(v))
      fatal_at(vlog_loc(v), "missing value in assignment pattern and there "
               "is no default");

   return def;
}

static mir_value_t vlog_lower_array_pattern(vlog_gen_t *g, vlog_node_t v,
                                            const type_info_t *ti,
                                            const unsigned *keys, int nelems,
                                            vlog_node_t def)
{
   // The elements of an unpacked array are copied one by one as inserting
   // each in a vector would take a time proportional to the square of the
   // number of elements

   vlog_node_t dt = vlog_type(v);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   const unsigned size = ti->size / nelems;
   mir_type_t t_elem = vlog_slice_type(g, ti->type, size, false);

   mir_value_t bits = vlog_add_bits(g, ti->size);

   // Only the first copy of a replicated pattern is evaluated
   const int nparams = vlog_params(v);
   const int nfirst = vlog_has_value(v) ? nparams : nelems;

   int nset = 0;
   for (int i = 0; i < nparams; i++) {
      if (keys[i] != UINT_MAX)
         nset++;
   }

   if (nset < nfirst) {
      if (def == NULL && !vlog_has_type_keys(v))
         fatal_at(vlog_loc(v), "missing value in assignment pattern and there "
                  "is no default");

      mir_value_t value;
      if (def != NULL && vlog_kind(def) == V_PATTERN_EXPR
          && vlog_find_type_key(v, dt, 1) == NULL)
         value = vlog_lower_as_type(g, def, t_elem);
      else
         value = vlog_lower_pattern_fill(g, dt, 1, t_elem, v, def);

      vlog_unpack_at(g, value, mir_build_array_ref(g->mu, bits, zero));

      if (nelems > 1) {
         vlog_loop_t loop;
         mir_value_t i = vlog_loop_start(g, &loop, 1);
         mir_value_t pos = vlog_scaled_index(g, i, size);
         mir_build_copy(g->mu, mir_build_array_ref(g->mu, bits, pos),
                        mir_build_array_ref(g->mu, bits, zero),
                        mir_const(g->mu, t_offset, size));
         vlog_loop_end(g, &loop, nelems);
      }
   }

   for (int i = 0; i < nparams; i++) {
      if (keys[i] == UINT_MAX)
         continue;

      vlog_node_t elem = vlog_right(vlog_param(v, i));
      mir_value_t value;
      if (size == 32 && vlog_subkind(dt) == DT_STRING)
         value = vlog_lower_string_part(g, elem, t_elem);
      else
         value = vlog_lower_pattern_value(g, elem, dt, t_elem);
      mir_value_t pos = mir_const(g->mu, t_offset, keys[i] * size);
      vlog_unpack_at(g, value, mir_build_array_ref(g->mu, bits, pos));
   }

   if (nfirst < nelems) {
      vlog_loop_t loop;
      mir_value_t i = vlog_loop_start(g, &loop, 1);
      mir_value_t pos = vlog_scaled_index(g, i, size * nparams);
      mir_build_copy(g->mu, mir_build_array_ref(g->mu, bits, pos),
                     mir_build_array_ref(g->mu, bits, zero),
                     mir_const(g->mu, t_offset, size * nparams));
      vlog_loop_end(g, &loop, nelems / nparams);
   }

   return mir_build_pack(g->mu, ti->type,
                         mir_build_array_ref(g->mu, bits, zero));
}

static mir_value_t vlog_lower_joined_pattern(vlog_gen_t *g, vlog_node_t v)
{
   // The size of the concatenation is only checked when it is evaluated

   array_type_t type = vlog_array_type(v);

   // The type of an element does not always have a node in the syntax
   // tree: use that of an operand, which is equivalent
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t right = vlog_right(vlog_param(v, i));
      if ((vlog_kind(right) != V_PATTERN_EXPR || vlog_params(right) > 0)
          && vlog_is_spread(vlog_type(v), right)) {
         type.elem = vlog_array_type(right).elem;
         break;
      }
   }

   const array_type_t queue = vlog_queue_of(type.elem);

   mir_value_t handle = vlog_lower_dynamic_pattern(g, v, type.elem);
   return vlog_convert_array(g, v, &type, &queue, handle);
}

static mir_value_t vlog_lower_pattern_expr(vlog_gen_t *g, vlog_node_t v,
                                           mir_type_t context)
{
   vlog_node_t dt = vlog_type(v);
   const type_info_t *ti = vlog_type_info(g, dt);

   const bool has_dynamic = vlog_has_dynamic_dims(dt);
   if (vlog_kind(dt) != V_STRUCT_DECL) {
      // The operands of a concatenation may be arrays
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         vlog_node_t item = vlog_param(v, i);
         if (vlog_has_left(item) && vlog_kind(vlog_left(item)) == V_EMPTY
             && vlog_is_spread(dt, vlog_right(item)))
            return vlog_lower_joined_pattern(g, v);
      }
   }

   mir_value_t result = vlog_lower_x(g, ti->type);

   const int width = mir_get_size(g->mu, mir_get_type(g->mu, result));

   vlog_node_t dim = NULL;
   int nelems;
   if (has_dynamic) {
      dim = vlog_shape_dim(vlog_shape_of(dt), 0);
      nelems = vlog_size(dim);
   }
   else
   if (vlog_kind(dt) == V_DATA_TYPE) {
      dim = vlog_range(dt, 0);
      nelems = vlog_size(dim);
   }
   else
      nelems = vlog_decls(dt);

   const int nparams = vlog_params(v);

   int count = nparams;
   if (vlog_has_value(v)) {
      const int64_t repeat = vlog_must_be_const(vlog_value(v));
      if (repeat <= 0)
         fatal_at(vlog_loc(vlog_value(v)), "replication count of an "
                  "assignment pattern must be positive");
      count = MIN(repeat * nparams, INT_MAX);
   }

   unsigned *keys LOCAL = xmalloc_array(nparams, sizeof(unsigned));
   vlog_node_t def = NULL;
   for (int i = 0; i < nparams; i++) {
      vlog_node_t item = vlog_param(v, i);
      keys[i] = UINT_MAX;

      if (!vlog_has_left(item))
         def = vlog_right(item);
      else if (is_data_type(vlog_left(item)))
         continue;   // Used for the elements without another key
      else if (vlog_kind(vlog_left(item)) == V_EMPTY) {
         keys[i] = i;   // Associated by position

         if (count != nelems)
            fatal_at(vlog_loc(v), "expected %d elements in assignment pattern "
                     "but have %d", nelems, count);
      }
      else if (dim != NULL) {
         int64_t kval;
         mir_value_t index;
         if (vlog_get_const(vlog_left(item), &kval)
             && kval >= INT_MIN && kval <= INT_MAX)
            index = mir_const_vec(g->mu, mir_vec2_type(g->mu, 32, true),
                                  (uint32_t)kval, 0);
         else
            index = vlog_lower_rvalue(g, vlog_left(item));

         mir_value_t key = vlog_lower_array_off(g, dim, 0, index);

         int64_t ival;
         if (mir_get_const(g->mu, key, &ival) && ival >= 0 && ival < nelems)
            keys[i] = ival;
         else
            fatal_at(vlog_loc(vlog_left(item)), "assignment pattern key is "
                     "not a valid constant index");
      }
      else {
         vlog_node_t f = vlog_ref(vlog_left(item));
         const int ndecls = vlog_decls(dt);
         for (int j = 0; j < ndecls; j++) {
            vlog_node_t d = vlog_decl(dt, j);
            if (d == f) {
               keys[i] = j;
               break;
            }
         }
      }
   }

   if (has_dynamic) {
      // Array of a fixed size with dynamic arrays as elements
      array_info_t info;
      vlog_get_array_info(g, vlog_array_type(v).elem, &info);

      mir_type_t t_offset = mir_offset_type(g->mu);
      const int size = width / nelems;
      mir_type_t t_part = vlog_slice_type(g, ti->type, size, false);

      for (int i = 0; i < nelems; i++) {
         vlog_node_t elem = vlog_pattern_elem(v, keys, i, def);
         mir_value_t value = vlog_lower_element(g, &info, elem);
         result = mir_build_insert(g->mu, mir_build_cast(g->mu, t_part, value),
                                   result,
                                   mir_const(g->mu, t_offset, i * size));
      }

      return result;
   }

   if (dim != NULL && vlog_subkind(dim) == V_DIM_UNPACKED && width > 1) {
      result = vlog_lower_array_pattern(g, v, ti, keys, nelems, def);
      return vlog_widen_vector(g, result, context);
   }

   switch (vlog_kind(dt)) {
   case V_DATA_TYPE:
      {
         mir_type_t t_offset = mir_offset_type(g->mu);
         const int size = width / nelems;
         mir_type_t t_elem = vlog_slice_type(g, ti->type, size, false);

         for (int i = 0; i < nelems; i++) {
            vlog_node_t elem = vlog_pattern_elem(v, keys, i, def);

            mir_value_t cast;
            if (elem == def)
               cast = vlog_lower_pattern_fill(g, dt, 1, t_elem, v, def);
            else
               cast = vlog_lower_as_type(g, elem, t_elem);

            mir_value_t pos = mir_const(g->mu, t_offset, i * size);
            result = mir_build_insert(g->mu, cast, result, pos);
         }
      }
      break;
   case V_STRUCT_DECL:
      {
         mir_type_t t_offset = mir_offset_type(g->mu);

         for (int i = 0; i < nelems; i++) {
            vlog_node_t elem = vlog_pattern_elem(v, keys, i, def);
            vlog_node_t f = vlog_decl(dt, i);

            const type_info_t *fti = vlog_element_info(g, vlog_type(f));
            mir_value_t cast;
            if (elem == def)
               cast = vlog_lower_pattern_fill(g, f, 0, fti->type, v, def);
            else
               cast = vlog_lower_as_decl(g, f, elem, fti);

            mir_type_t t_part = vlog_slice_type(g, ti->type, fti->size, false);
            mir_value_t uns = mir_build_cast(g->mu, t_part, cast);
            mir_value_t pos =
               mir_const(g->mu, t_offset, vlog_member_offset(dt, f));
            result = mir_build_insert(g->mu, uns, result, pos);
         }
      }
      break;
   default:
      should_not_reach_here();
   }

   return vlog_widen_vector(g, result, context);
}

static mir_value_t vlog_lower_inc_dec(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);
   const bool minus = vlog_subkind(v) == V_INCDEC_MINUS;

   const int nsaved = g->saved.count;
   vlog_save_indexes(g, target);

   mir_value_t prev = vlog_lower_old_value(g, target), next;
   mir_type_t type = mir_get_type(g->mu, prev);

   if (mir_is(g->mu, prev, MIR_TYPE_REAL)) {
      mir_value_t one = mir_const_real(g->mu, type, 1.0);
      if (minus)
         next = mir_build_sub(g->mu, type, prev, one);
      else
         next = mir_build_add(g->mu, type, prev, one);
   }
   else {
      mir_type_t t_bit = mir_vec2_type(g->mu, 1, false);
      mir_value_t bit = mir_const_vec(g->mu, t_bit, 1, 0);
      mir_value_t one = mir_build_cast(g->mu, type, bit);
      mir_vec_op_t op = minus ? MIR_VEC_SUB : MIR_VEC_ADD;
      next = mir_build_binary(g->mu, op, type, prev, one);
   }

   vlog_assign_variable(g, target, next, NULL);

   ATRIM(g->saved, nsaved);

   // The value of a postfix expression is that before the operation, see
   // 1800-2023 section 11.4.2
   return vlog_kind(v) == V_POSTFIX ? prev : next;
}

static mir_value_t vlog_lower_output_arg(vlog_gen_t *g, vlog_node_t port,
                                         vlog_node_t arg)
{
   // Copy the actual into a temporary and return a pointer to it

   const type_info_t *ti = vlog_decl_info(g, port);

   ident_t name = ident_uniq("%s.tmp", istr(vlog_ident(port)));
   mir_value_t tmp = mir_add_var(g->mu, ti->type, ti->stamp, name, 0);

   mir_value_t init;
   if (vlog_subkind(port) == V_PORT_OUTPUT)
      init = vlog_lower_type_default(g, vlog_type(port));
   else
      init = vlog_lower_as_decl(g, port, arg, ti);

   mir_build_store(g->mu, tmp, init);
   return tmp;
}

typedef struct {
   mir_value_t value;
   bool        by_ref;    // Otherwise a pointer to a temporary
   mir_value_t owner;     // Variable with the array which has the element
} ref_arg_t;

static void vlog_pin_arrays(vlog_gen_t *g, const ref_arg_t *refs, int nrefs,
                            int count)
{
   // The elements of a dynamic array or queue must not move while there is
   // a reference to one of them

   if (refs == NULL)
      return;

   for (int i = 0; i < nrefs; i++) {
      if (refs[i].by_ref && !mir_is_null(refs[i].owner))
         vlog_string_op(g, ARRAY_PIN, vlog_handle_type(g), 2,
                        mir_build_load(g->mu, refs[i].owner),
                        mir_const(g->mu, mir_offset_type(g->mu), count));
   }
}

static bool vlog_has_ref_ports(vlog_node_t decl)
{
   const int nports = vlog_ports(decl);
   for (int i = 0; i < nports; i++) {
      if (vlog_is_ref_port(vlog_port(decl, i)))
         return true;
   }

   return false;
}

static mir_value_t vlog_lower_ref_args(vlog_gen_t *g, vlog_node_t v,
                                       ref_arg_t *refs)
{
   // Find the signals or the pointers to the variables that are passed by
   // reference.  The result is false if one of them is an element outside
   // the bounds of its array.

   vlog_node_t decl = vlog_ref(v);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   mir_value_t in_range = mir_const(g->mu, mir_bool_type(g->mu), 1);

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t port = vlog_port(decl, i);
      if (!vlog_is_ref_port(port))
         continue;

      vlog_node_t p = vlog_param(v, i);
      vlog_check_array_size(port, p);

      const type_info_t *ti = vlog_decl_info(g, port);

      const bool save_owner = g->want_owner;
      g->want_owner = vlog_has_dynamic_select(p);

      vlog_select_t select = vlog_lower_target(g, p);

      if (g->want_owner) {
         mir_value_t var = mir_add_var(g->mu, vlog_handle_type(g),
                                       MIR_NULL_STAMP, ident_uniq("owner"), 0);
         mir_build_store(g->mu, var, g->owner);
         refs[i].owner = var;

         // An element outside the bounds is a temporary
         in_range = mir_build_and(g->mu, in_range,
                                  mir_build_test(g->mu, g->owner));
      }

      g->want_owner = save_owner;

      if (vlog_is_real_element(p) && vlog_is_real_element(port)
          && mir_get_class(g->mu, select.type) != MIR_TYPE_REAL
          && vlog_is_short_type(p) == vlog_is_short_type(port)) {
         // Only the bits of the number are stored so a temporary is needed,
         // but a task may run for some time
         if (vlog_kind(decl) == V_TASK_DECL)
            fatal_at(vlog_loc(p), "sorry, a real number in an array or "
                     "structure cannot be passed by reference to a task");
         continue;
      }

      // A member of a structure is stored with the type of the structure so
      // compare the types in the declarations
      const vlog_shape_t shape = vlog_shape_of(p);
      const bool is_dynamic = vlog_shape_dynamic(shape);
      const bool has_type =
         shape.decl == NULL || !vlog_has_dynamic_dims(shape.decl)
         || vlog_shape_unpacked(shape) == 0;
      vlog_node_t type = has_type ? vlog_get_type(p) : NULL;
      mir_type_t actual = type == NULL || select.nelems > 1
         ? select.type : vlog_type_info(g, type)->type;

      const bool twostate =
         type == NULL ? ti->twostate : vlog_type_info(g, type)->twostate;

      if (is_dynamic && vlog_is_dynamic(port)) {
         // Report an error if the elements have different types
         mir_value_t handle = vlog_load_handle(g, &select);
         const array_type_t to = vlog_array_type(port);
         const array_type_t from = vlog_array_type(p);
         vlog_convert_array(g, p, &to, &from, handle);
      }

      if (select.size != ti->size || twostate != ti->twostate
          || is_dynamic != vlog_is_dynamic(port)
          || (mir_get_class(g->mu, actual) == MIR_TYPE_REAL)
          != (mir_get_class(g->mu, ti->type) == MIR_TYPE_REAL)
          || mir_is_string(g->mu, actual) != mir_is_string(g->mu, ti->type)) {
         diag_t *d = diag_new(DIAG_FATAL, vlog_loc(p));
         diag_printf(d, "the type of an argument passed by reference must be "
                     "the same as that of %pQ", vlog_ident(port));
         diag_hint(d, vlog_loc(port), "%pQ declared here", vlog_ident(port));
         diag_emit(d);
         fatal_exit(EXIT_FAILURE);
      }

      if (mir_is_signal(g->mu, select.obj)) {
         mir_value_t valid =
            mir_build_cmp(g->mu, MIR_CMP_NEQ, select.count, zero);
         in_range = mir_build_and(g->mu, in_range, valid);

         mir_value_t offset = mir_build_select(g->mu, t_offset, valid,
                                               select.dst_offset, zero);
         refs[i].value = mir_build_array_ref(g->mu, select.obj, offset);
         refs[i].by_ref = true;
         continue;
      }

      // Part of a local variable cannot have a pointer
      int64_t offset;
      if (!mir_is(g->mu, select.obj, MIR_TYPE_POINTER) || select.nelems > 1
          || !mir_get_const(g->mu, select.dst_offset, &offset) || offset != 0)
         continue;

      mir_type_t t_elem =
         mir_get_elem(g->mu, mir_get_type(g->mu, select.obj));
      if (!mir_equals(t_elem, ti->type))
         continue;

      mir_value_t valid =
         mir_build_cmp(g->mu, MIR_CMP_NEQ, select.count, zero);
      in_range = mir_build_and(g->mu, in_range, valid);

      refs[i].value = select.obj;
      refs[i].by_ref = true;
   }

   return in_range;
}

static ident_t vlog_ref_variant(vlog_gen_t *g, vlog_node_t decl, ident_t name,
                                const ref_arg_t *refs)
{
   // There is a different version of the subroutine for each combination of
   // signals and pointers to variables

   LOCAL_TEXT_BUF tb = tb_new();
   bool have_signal = false;

   const int nports = vlog_ports(decl);
   for (int i = 0; i < nports; i++) {
      if (!vlog_is_ref_port(vlog_port(decl, i)))
         continue;
      else if (refs[i].by_ref && mir_is_signal(g->mu, refs[i].value)) {
         tb_append(tb, 's');
         have_signal = true;
      }
      else
         tb_append(tb, 'v');
   }

   return have_signal
      ? ident_sprintf("%s@ref%s", istr(name), tb_get(tb)) : name;
}

static bool vlog_is_ref_signal(mir_unit_t *mu, vlog_node_t decl, int nth)
{
   // Inverse of vlog_ref_variant

   const char *name = istr(mir_get_name(mu, MIR_NULL_VALUE));
   const char *suffix = strrchr(name, '@');
   if (suffix == NULL || strncmp(suffix, "@ref", 4) != 0)
      return false;

   int pos = 4;
   for (int i = 0; i < nth; i++)
      pos += vlog_is_ref_port(vlog_port(decl, i));

   return suffix[pos] == 's';
}

static void vlog_lower_ref_port(vlog_gen_t *g, vlog_node_t decl, int nth)
{
   vlog_node_t port = vlog_port(decl, nth);
   const type_info_t *ti = vlog_decl_info(g, port);
   ident_t name = vlog_ident(port);

   mir_type_t type = vlog_is_ref_signal(g->mu, decl, nth)
      ? ti->signal : mir_pointer_type(g->mu, ti->type);

   mir_value_t param = mir_add_param(g->mu, type, MIR_NULL_STAMP, name);

   // The parameter is not available after the process is suspended
   mir_value_t var = mir_add_var(g->mu, type, MIR_NULL_STAMP, name, 0);
   mir_build_store(g->mu, var, param);
   mir_put_object(g->mu, port, var);
}

static mir_value_t vlog_lower_dpi_bounds(vlog_gen_t *g, vlog_node_t port,
                                         vlog_node_t arg, mir_value_t handle)
{
   // The bounds of the actual are visible through an open array argument,
   // those of a dynamic array are the default

   if (!vlog_is_dynamic(port) || vlog_is_dynamic(arg))
      return handle;

   vlog_node_t dim = NULL;
   if (vlog_kind(arg) == V_PART_SELECT) {
      if (vlog_subkind(arg) != V_RANGE_CONST)
         fatal_at(vlog_loc(arg), "sorry, a part of an array with a variable "
                  "position is not supported as an open array argument");

      dim = arg;
   }
   else {
      const vlog_shape_t s = vlog_shape_of(arg);
      if (s.decl != NULL && vlog_shape_unpacked(s) > 0)
         dim = vlog_shape_dim(s, 0);
   }

   int64_t left, right;
   if (dim == NULL || !vlog_bounds(dim, &left, &right))
      return handle;

   mir_type_t t_offset = mir_offset_type(g->mu);
   return vlog_string_op(g, ARRAY_BOUNDS, vlog_handle_type(g), 3, handle,
                         mir_const(g->mu, t_offset, left),
                         mir_const(g->mu, t_offset, right));
}

static void vlog_lower_dpi_args(vlog_gen_t *g, vlog_node_t v,
                                mir_value_t *args)
{
   vlog_node_t decl = vlog_ref(v);
   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t port = vlog_port(decl, i), arg = vlog_param(v, i);
      if (!vlog_is_dynamic(port))
         continue;
      else if (vlog_subkind(port) == V_PORT_INPUT)
         args[i] = vlog_lower_dpi_bounds(g, port, arg, args[i]);
      else {
         mir_value_t handle = mir_build_load(g->mu, args[i]);
         mir_build_store(g->mu, args[i],
                         vlog_lower_dpi_bounds(g, port, arg, handle));
      }
   }
}

// The first word in every object of a class is the address of a table:
//
//      0       Number of classes that this one extends
//      3n + 1  Address of the table for the class at depth N
//      3n + 2  Code of virtual method N
//      3n + 3  Context for virtual method N
//
// Each class has a separate table so its address identifies the class.

static ident_t vlog_table_name(vlog_node_t class)
{
   return ident_sprintf("%s$table", istr(vlog_ident(class)));
}

static ident_t vlog_method_name(vlog_node_t method)
{
   // Name without that of the class

   return ident_rfrom(vlog_ident(method), ':') ?: vlog_ident(method);
}

static void vlog_find_virtual_methods(vlog_node_t class, node_list_t *list)
{
   // Methods which are called for an object of this class

   vlog_node_t base = vlog_base_class(class);
   if (base != NULL)
      vlog_find_virtual_methods(base, list);

   const int ndecls = vlog_decls(class);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t ref = vlog_decl(class, i);
      if (vlog_kind(ref) != V_REF)
         continue;

      vlog_node_t d = vlog_ref(ref);
      switch (vlog_kind(d)) {
      case V_FUNC_DECL:
      case V_TASK_DECL:
         if (!(vlog_flags(d) & VLOG_F_VIRTUAL))
            continue;
         break;
      default:
         continue;
      }

      int pos = 0;
      for (; pos < list->count; pos++) {
         if (vlog_method_name(list->items[pos]) == vlog_ident(ref))
            break;
      }

      if (pos < list->count)
         list->items[pos] = d;
      else
         APUSH(*list, d);
   }
}

static unsigned vlog_table_size(vlog_node_t class, unsigned nmethods)
{
   return 1 + 3 * MAX(vlog_class_depth(class) + 1, nmethods);
}

static mir_type_t vlog_table_type(vlog_gen_t *g, vlog_node_t class)
{
   node_list_t methods = {};
   vlog_find_virtual_methods(class, &methods);

   const unsigned size = vlog_table_size(class, methods.count);
   ACLEAR(methods);

   return mir_carray_type(g->mu, size, vlog_handle_type(g));
}

static mir_value_t vlog_class_table(vlog_gen_t *g, vlog_node_t class)
{
   // Address of the table as a number

   mir_type_t t_offset = mir_offset_type(g->mu);

   int hops;
   mir_value_t ptr, var = mir_search_object(g->mu, class, &hops);
   if (mir_is_null(var)) {
      mir_value_t context = vlog_scope_context(g, class);
      ptr = mir_build_link_var(g->mu, context, vlog_table_name(class),
                               vlog_handle_type(g));
   }
   else if (hops > 0)
      ptr = mir_build_var_upref(g->mu, hops, var.id);
   else
      ptr = var;

   mir_value_t first =
      mir_build_array_ref(g->mu, ptr, mir_const(g->mu, t_offset, 0));
   return mir_build_cast(g->mu, vlog_handle_type(g), first);
}

static mir_value_t vlog_element_ref(vlog_gen_t *g, mir_value_t array,
                                    mir_value_t pos)
{
   // A vector with one bit is unpacked to a scalar: the only position is
   // zero, and any other is used with a count of zero
   if (mir_is(g->mu, array, MIR_TYPE_INT))
      return array;

   return mir_build_array_ref(g->mu, array, pos);
}

static mir_value_t vlog_table_entry(vlog_gen_t *g, mir_value_t table,
                                    unsigned pos)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_pointer = mir_pointer_type(g->mu, vlog_handle_type(g));
   mir_value_t ptr = mir_build_cast(g->mu, t_pointer, table);
   return mir_build_load(g->mu,
                         mir_build_array_ref(g->mu, ptr,
                                             mir_const(g->mu, t_offset, pos)));
}

static mir_value_t vlog_object_table(vlog_gen_t *g, vlog_node_t class,
                                     mir_value_t context)
{
   mir_value_t link = mir_build_link_var(g->mu, context, ident_new("$class"),
                                         vlog_handle_type(g));
   return mir_build_load(g->mu, link);
}

static void vlog_add_class_table(vlog_gen_t *g, vlog_node_t class)
{
   mir_value_t var = mir_add_var(g->mu, vlog_table_type(g, class),
                                 MIR_NULL_STAMP, vlog_table_name(class), 0);
   mir_put_object(g->mu, class, var);
}

static void vlog_store_table(vlog_gen_t *g, mir_value_t var, unsigned pos,
                             mir_value_t value)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_build_store(g->mu,
                   mir_build_array_ref(g->mu, var,
                                       mir_const(g->mu, t_offset, pos)),
                   mir_build_cast(g->mu, vlog_handle_type(g), value));
}

static void vlog_lower_virtual_table(vlog_gen_t *g, vlog_node_t body)
{
   // The value of a virtual interface is the address of a table with two
   // entries for each net, variable and subroutine of the instance

   const int nslots = vlog_virtual_slot(body, NULL);
   mir_type_t t_handle = vlog_handle_type(g);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t null = mir_const_vec(g->mu, t_handle, 0, 0);

   mir_type_t t_table = mir_carray_type(g->mu, MAX(2, 2 * nslots), t_handle);
   mir_value_t table = mir_add_var(g->mu, t_table, MIR_NULL_STAMP,
                                   ident_new("$vif$table"), 0);

   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      int slot;

      mir_value_t entry = null, context = null;
      switch (vlog_kind(d)) {
      case V_NET_DECL:
      case V_VAR_DECL:
         {
            int hops;
            mir_value_t var = mir_search_object(g->mu, d, &hops);
            if ((slot = vlog_virtual_slot(body, vlog_ident(d))) < 0
                || mir_is_null(var))
               continue;
            else if (mir_get_class(g->mu, mir_get_var_type(g->mu, var))
                     == MIR_TYPE_CARRAY)
               var = mir_build_array_ref(g->mu, var,
                                         mir_const(g->mu, t_offset, 0));
            entry = var;
         }
         break;
      case V_FUNC_DECL:
      case V_TASK_DECL:
         {
            if ((slot = vlog_virtual_slot(body, vlog_ident(d))) < 0)
               continue;

            ident_t name = ident_prefix(vlog_ident2(d), vlog_ident(d), '.');
            entry = mir_build_subprogram(g->mu, name, t_handle);
            context = mir_build_context_upref(g->mu, 0);
         }
         break;
      default:
         continue;
      }

      vlog_store_table(g, table, 2 * slot, entry);
      vlog_store_table(g, table, 2 * slot + 1, context);
   }

   mir_value_t var = mir_add_var(g->mu, t_handle, MIR_NULL_STAMP,
                                 vlog_instance_value_name(), 0);
   mir_value_t first =
      mir_build_array_ref(g->mu, table, mir_const(g->mu, t_offset, 0));
   mir_build_store(g->mu, var, mir_build_cast(g->mu, t_handle, first));
}

static void vlog_init_class_table(vlog_gen_t *g, vlog_node_t class)
{
   int hops;
   mir_value_t var = mir_search_object(g->mu, class, &hops);
   assert(!mir_is_null(var) && hops == 0);

   mir_type_t t_handle = vlog_handle_type(g);
   const unsigned depth = vlog_class_depth(class);

   vlog_store_table(g, var, 0, mir_const_vec(g->mu, t_handle, depth, 0));

   vlog_node_t it = class;
   for (int i = depth; i >= 0; i--, it = vlog_base_class(it))
      vlog_store_table(g, var, 1 + 3 * i, vlog_class_table(g, it));

   node_list_t methods = {};
   vlog_find_virtual_methods(class, &methods);

   for (int i = 0; i < methods.count; i++) {
      vlog_node_t d = methods.items[i];
      mir_value_t code = mir_const_vec(g->mu, t_handle, 0, 0), context = code;
      if (!(vlog_flags(d) & VLOG_F_ABSTRACT)) {
         ident_t name = ident_prefix(vlog_ident2(d), vlog_ident(d), '.');
         code = mir_build_subprogram(g->mu, name, t_handle);
         context = vlog_scope_context(g, d);
      }

      vlog_store_table(g, var, 2 + 3 * i, code);
      vlog_store_table(g, var, 3 + 3 * i, context);
   }

   ACLEAR(methods);
}

static bool vlog_is_interface_call(vlog_node_t v)
{
   // True for a call of a subroutine in a virtual interface

   return vlog_has_value(v) && vlog_is_virtual_ref(vlog_value(v));
}

static mir_value_t vlog_lower_interface_call(vlog_gen_t *g, vlog_node_t v,
                                             mir_value_t *context)
{
   // Returns the variable with the address of the code

   mir_value_t scope;
   mir_value_t code = vlog_lower_virtual_entry(g, vlog_value(v), &scope);

   ident_t name = vlog_has_ident2(vlog_ref(v))
      ? vlog_ident2(vlog_ref(v)) : vlog_instance_value_name();
   *context = mir_build_cast(g->mu, mir_context_type(g->mu, name), scope);

   mir_value_t var = mir_add_var(g->mu, vlog_handle_type(g), MIR_NULL_STAMP,
                                 ident_uniq("method"), 0);
   mir_build_store(g->mu, var, code);
   return var;
}

static bool vlog_is_virtual_call(vlog_node_t v)
{
   if (vlog_is_interface_call(v))
      return true;

   vlog_node_t d = vlog_ref(v);
   if (!(vlog_flags(d) & VLOG_F_VIRTUAL))
      return false;

   // The method of the base class is called directly with "super"
   vlog_node_t object = vlog_param(v, 0);
   return vlog_kind(object) != V_REF || !icmp(vlog_ident(object), "super");
}

static mir_value_t vlog_lower_virtual(vlog_gen_t *g, vlog_node_t v,
                                      mir_value_t *args)
{
   // Find the method for the class of the object at run time.  Returns the
   // variable with the address of the code.

   vlog_node_t decl = vlog_ref(v);
   vlog_node_t class = vlog_get_type(vlog_port(decl, 0));

   node_list_t methods = {};
   vlog_find_virtual_methods(class, &methods);

   int slot = 0;
   for (; methods.items[slot] != decl; slot++)
      assert(slot + 1 < methods.count);

   ACLEAR(methods);

   mir_value_t context = vlog_class_pointer(g, class, args[1], NULL);
   mir_value_t table = vlog_object_table(g, class, context);

   mir_value_t code = vlog_table_entry(g, table, 2 + 3 * slot);
   mir_value_t scope = vlog_table_entry(g, table, 3 + 3 * slot);

   args[0] = mir_build_cast(g->mu, mir_context_type(g->mu,
                                                    vlog_scope_name(decl)),
                            scope);

   mir_value_t var = mir_add_var(g->mu, vlog_handle_type(g), MIR_NULL_STAMP,
                                 ident_uniq("method"), 0);
   mir_build_store(g->mu, var, code);
   return var;
}

static void vlog_check_method_object(vlog_gen_t *g, vlog_node_t v,
                                     mir_value_t handle)
{
   vlog_node_t object = vlog_param(v, 0);
   if (vlog_kind(object) == V_REF
       && vlog_kind(vlog_ref(object)) == V_TF_PORT_DECL
       && vlog_ident(object) == ident_new("this")
       && vlog_ident(vlog_ref(object)) == ident_new("this"))
      return;   // Checked by the caller
   else if (vlog_kind(object) == V_CLASS_NEW)
      return;

   vlog_class_pointer(g, vlog_get_type(vlog_port(vlog_ref(v), 0)), handle, v);
}

static void vlog_no_signal_refs(vlog_gen_t *g, vlog_node_t decl,
                                ref_arg_t *refs)
{
   // The version of a virtual method for signals is not known

   const int nports = vlog_ports(decl);
   for (int i = 0; i < nports; i++) {
      if (refs[i].by_ref && mir_is_signal(g->mu, refs[i].value))
         refs[i].by_ref = false;
   }
}

static void vlog_has_forks_cb(vlog_node_t v, void *context)
{
   bool *found = context;
   *found = true;
}

static bool vlog_has_forks(vlog_node_t v)
{
   bool found = false;
   vlog_visit_only(v, vlog_has_forks_cb, &found, V_FORK);
   return found;
}

static mir_value_t vlog_lower_func_args(vlog_gen_t *g, vlog_node_t v,
                                        const ref_arg_t *refs)
{
   vlog_node_t decl = vlog_ref(v);
   ident_t func = ident_prefix(vlog_ident2(decl), vlog_ident(decl), '.');

   // Functions in packages do not reference any object in an instance
   const bool is_method = vlog_flags(decl) & VLOG_F_METHOD;
   bool package = !is_method && (vlog_flags(decl) & VLOG_F_PACKAGE);

   ident_t scope = package ? NULL : vlog_scope_name(decl);
   if (package && !(vlog_flags(decl) & VLOG_F_CONST)
       && mir_get_parent(g->mu) != NULL && vlog_has_forks(decl)) {
      // The processes need an instance so generate a copy of the function in
      // each one which calls it
      scope = mir_get_parent(g->mu);
      func = ident_sprintf("%s.%s", istr(scope), istr(func));
      package = false;
   }

   if (mir_get_kind(g->mu) == MIR_UNIT_THUNK || g->constfunc) {
      func = ident_sprintf("%s@const", istr(func));

      if (!package) {
         // The copies of a function in different instances may not have the
         // same types and parameters
         mir_context_t *mc = mir_get_context(g->mu);
         object_t *obj = vlog_to_object(decl);
         bool fresh;
         func = mir_private_name(mc, obj, istr(func), &fresh);
         if (fresh)
            mir_defer(mc, func, NULL, MIR_UNIT_FUNCTION, vlog_lower_func_decl,
                      obj);
      }
   }

   const bool is_virtual = vlog_is_interface_call(v);

   ident_t variant = func;
   if (refs != NULL && !is_virtual)
      variant = vlog_ref_variant(g, decl, func, refs);

   const bool is_copy = scope != NULL && !is_method
      && (vlog_flags(decl) & VLOG_F_PACKAGE);

   if (is_virtual)
      ;
   else if (package || is_copy || variant != func)
      mir_defer(mir_get_context(g->mu), variant, scope, MIR_UNIT_FUNCTION,
                vlog_lower_func_decl, vlog_to_object(decl));

   const int nparams = vlog_params(v);
   mir_value_t *args LOCAL =
      xmalloc_array(nparams + 1, sizeof(mir_value_t));

   mir_value_t context = MIR_NULL_VALUE, code = MIR_NULL_VALUE;
   if (is_virtual)
      code = vlog_lower_interface_call(g, v, &context);
   else if (!package)
      context = vlog_context_for_call(g, v);

   int pos = 0;
   if (!mir_is_null(context))
      args[pos++] = context;

   const int first = pos, nsaved = g->saved.count;

   for (int i = 0; i < nparams; i++) {
      vlog_node_t port = vlog_port(decl, i);
      vlog_check_array_size(port, vlog_param(v, i));
      vlog_check_virtual_value(port, vlog_param(v, i));

      if (vlog_subkind(port) == V_PORT_INPUT) {
         const type_info_t *ti = vlog_decl_info(g, port);
         args[pos++] = vlog_lower_as_decl(g, port, vlog_param(v, i), ti);

         if (i == 0 && is_method) {
            const saved_value_t this = { port, args[first] };
            APUSH(g->saved, this);
         }
      }
      else if (refs != NULL && refs[i].by_ref)
         args[pos++] = refs[i].value;
      else
         args[pos++] = vlog_lower_output_arg(g, port, vlog_param(v, i));
   }

   ATRIM(g->saved, nsaved);

   if (vlog_dpi_call(decl) != NULL)
      vlog_lower_dpi_args(g, v, args + first);

   mir_type_t type = MIR_NULL_TYPE;
   if (vlog_has_type(decl))
      type = vlog_decl_info(g, decl)->type;

   vlog_pin_arrays(g, refs, nparams, 1);

   if (is_method)
      vlog_check_method_object(g, v, args[first]);

   mir_value_t result;
   if (is_virtual)
      result = mir_build_indirect_fcall(g->mu, code, type, MIR_NULL_STAMP,
                                        args, pos);
   else if (is_method && vlog_is_virtual_call(v)) {
      mir_value_t var = vlog_lower_virtual(g, v, args);
      result = mir_build_indirect_fcall(g->mu, var, type, MIR_NULL_STAMP,
                                        args, pos);
   }
   else
      result = mir_build_fcall(g->mu, variant, type, MIR_NULL_STAMP,
                               args, pos);

   vlog_pin_arrays(g, refs, nparams, -1);

   if (vlog_has_type(decl))
      mir_build_consume(g->mu, result);

   for (int i = 0; i < nparams; i++) {
      switch (vlog_subkind(vlog_port(decl, i))) {
      case V_PORT_INPUT:
      case V_PORT_CONST_REF:
         break;
      default:
         if (refs == NULL || !refs[i].by_ref) {
            mir_value_t value = mir_build_load(g->mu, args[first + i]);
            vlog_copy_out(g, vlog_port(decl, i), vlog_param(v, i), value);
         }
      }
   }

   return result;
}

static mir_value_t vlog_lower_func_call(vlog_gen_t *g, vlog_node_t v)
{
   if (!vlog_has_ref(v))
      fatal_at(vlog_loc(v), "sorry, a function in another instance cannot be "
               "called in the initial value of a declaration");

   vlog_node_t decl = vlog_ref(v);
   if (!vlog_has_ref_ports(decl))
      return vlog_lower_func_args(g, v, NULL);

   const int nports = vlog_ports(decl);
   ref_arg_t *refs LOCAL = xcalloc_array(nports, sizeof(ref_arg_t));
   mir_value_t in_range = vlog_lower_ref_args(g, v, refs);

   if (vlog_is_virtual_call(v))
      vlog_no_signal_refs(g, decl, refs);

   int64_t range_const;
   if (mir_get_const(g->mu, in_range, &range_const)) {
      if (!range_const)
         memset(refs, '\0', nports * sizeof(ref_arg_t));

      return vlog_lower_func_args(g, v, refs);
   }

   mir_value_t result_var = MIR_NULL_VALUE;
   mir_type_t type = MIR_NULL_TYPE;
   if (vlog_has_type(decl)) {
      const type_info_t *ti = vlog_decl_info(g, decl);
      type = ti->type;
      result_var = mir_add_var(g->mu, type, ti->stamp, ident_uniq("result"),
                               0);
   }

   mir_block_t ref_bb = mir_add_block(g->mu);
   mir_block_t copy_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, in_range, ref_bb, copy_bb);

   for (int i = 0; i < 2; i++) {
      mir_set_cursor(g->mu, i == 0 ? ref_bb : copy_bb, MIR_APPEND);

      // An element outside the array has the default value and assignments
      // to it have no effect
      if (i == 1)
         memset(refs, '\0', nports * sizeof(ref_arg_t));

      mir_value_t result = vlog_lower_func_args(g, v, refs);
      if (!mir_is_null(result_var))
         mir_build_store(g->mu, result_var, result);

      mir_build_jump(g->mu, merge_bb);
   }

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);

   return mir_is_null(result_var)
      ? MIR_NULL_VALUE : mir_build_load(g->mu, result_var);
}

static mir_value_t vlog_lower_number(vlog_gen_t *g, number_t num,
                                     mir_type_t context)
{
   int width = number_width(num);
   const bool issigned = number_signed(num);

   if (!mir_is_null(context)) {
      // The sign bit, which may be X or Z, is not extended if the
      // whole expression is unsigned
      mir_class_t class = mir_get_class(g->mu, context);
      const bool negative = issigned && width > 0
         && number_bit(num, width - 1) != LOGIC_0;
      if ((class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4)
          && (!negative || mir_get_signed(g->mu, context)))
         width = MAX(width, mir_get_size(g->mu, context));
   }

   mir_type_t t_full = mir_vec4_type(g->mu, width, issigned);

   uint64_t alow, blow;
   number_word(num, 0, &alow, &blow);

   if (width <= 64) {
      mir_value_t vec = mir_const_vec(g->mu, t_full, alow, blow);
      return vlog_widen_vector(g, vec, context);
   }

   mir_type_t t_low = mir_vec4_type(g->mu, 64, false);
   mir_value_t low = mir_const_vec(g->mu, t_low, alow, blow);

   mir_value_t full = mir_build_cast(g->mu, t_full, low);

   mir_type_t t_offset = mir_offset_type(g->mu);

   for (int i = 64; i < width; i += 64) {
      uint64_t aword, bword;
      number_word(num, i / 64, &aword, &bword);

      if (aword == 0 && bword == 0)
         continue;

      const int part_size = MIN(width - i, 64);

      mir_type_t t_part = mir_vec4_type(g->mu, part_size, issigned);
      mir_value_t part = mir_const_vec(g->mu, t_part, aword, bword);

      mir_value_t pos = mir_const(g->mu, t_offset, width - i - part_size);
      full = mir_build_insert(g->mu, part, full, pos);
   }

   return vlog_widen_vector(g, full, context);
}

static mir_value_t vlog_lower_named_event(vlog_gen_t *g, vlog_node_t v,
                                          mir_value_t *in_range)
{
   vlog_node_t prefix = v;
   if (vlog_kind(v) == V_BIT_SELECT)
      prefix = vlog_value(v);

   if (vlog_kind(prefix) == V_HIER_REF && vlog_has_ref(prefix)) {
      // Could not be checked during analysis
      vlog_node_t decl = vlog_ref(prefix);
      if (!vlog_is_event_type(decl))
         fatal_at(vlog_loc(v), "%pQ is not a named event", vlog_ident(prefix));
   }

   vlog_select_t lvalue = vlog_lower_select(g, v);
   if (lvalue.size != 1)
      fatal_at(vlog_loc(v), "an array of named events cannot be used as a "
               "whole here");

   // The index of an element may be outside the array
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   *in_range = mir_build_cmp(g->mu, MIR_CMP_NEQ, lvalue.count, zero);
   mir_value_t offset = mir_build_select(g->mu, t_offset, *in_range,
                                         lvalue.dst_offset, zero);

   return mir_build_array_ref(g->mu, lvalue.obj, offset);
}

static mir_value_t vlog_reverse_slices(vlog_gen_t *g, mir_value_t value,
                                       int64_t slice, bool from_left)
{
   // Put the slices of a vector in the opposite order.  The slice that
   // may have fewer bits is at the left or at the right with FROM_LEFT.

   mir_type_t type = mir_get_type(g->mu, value);
   const int size = mir_get_size(g->mu, type);

   if (slice >= size)
      return value;

   mir_type_t t_offset = mir_offset_type(g->mu);

   const int whole = size / slice, rest = size % slice;
   const int src_rest = from_left ? size - rest : 0;
   const int dst_rest = from_left ? 0 : size - rest;
   const int src_first = from_left ? 0 : rest;
   const int dst_first = from_left ? rest : 0;

   if (whole <= 16) {
      mir_value_t result = value;

      for (int i = 0; i < whole + !!rest; i++) {
         const bool is_rest = i == whole;
         const int part = is_rest ? rest : slice;
         const int src = is_rest ? src_rest : src_first + i * slice;
         const int dst =
            is_rest ? dst_rest : dst_first + (whole - 1 - i) * slice;

         mir_type_t t_part = mir_vec4_type(g->mu, part, false);
         mir_value_t bits = mir_build_extract(g->mu, t_part, value,
                                              mir_const(g->mu, t_offset, src));
         result = mir_build_insert(g->mu, bits, result,
                                   mir_const(g->mu, t_offset, dst));
      }

      return result;
   }

   mir_type_t t_array = mir_carray_type(g->mu, size, mir_logic_type(g->mu));
   mir_value_t in = mir_add_var(g->mu, t_array, MIR_NULL_STAMP,
                                ident_uniq("stream"), MIR_VAR_TEMP);
   mir_value_t out = mir_add_var(g->mu, t_array, MIR_NULL_STAMP,
                                 ident_uniq("stream"), MIR_VAR_TEMP);

   mir_build_unpack(g->mu, value, 0, in);

   mir_value_t count = mir_const(g->mu, t_offset, slice);

   vlog_loop_t loop;
   mir_value_t i = vlog_loop_start(g, &loop, 0);
   mir_value_t off = mir_build_mul(g->mu, t_offset, i, count);
   mir_value_t src =
      mir_build_add(g->mu, t_offset, off,
                    mir_const(g->mu, t_offset, src_first));
   mir_value_t last =
      mir_const(g->mu, t_offset, dst_first + (whole - 1) * slice);
   mir_value_t dst = mir_build_sub(g->mu, t_offset, last, off);
   mir_build_copy(g->mu, mir_build_array_ref(g->mu, out, dst),
                  mir_build_array_ref(g->mu, in, src), count);
   vlog_loop_end(g, &loop, whole);

   if (rest > 0) {
      mir_value_t src = mir_const(g->mu, t_offset, src_rest);
      mir_value_t dst = mir_const(g->mu, t_offset, dst_rest);
      mir_build_copy(g->mu, mir_build_array_ref(g->mu, out, dst),
                     mir_build_array_ref(g->mu, in, src),
                     mir_const(g->mu, t_offset, rest));
   }

   mir_value_t zero = mir_const(g->mu, t_offset, 0);
   return mir_build_pack(g->mu, type, mir_build_array_ref(g->mu, out, zero));
}

static mir_value_t vlog_lower_stream(vlog_gen_t *g, vlog_node_t v,
                                     mir_type_t context)
{
   // See 1800-2023 section 11.4.14

   const vlog_stream_kind_t kind = vlog_subkind(v);
   const bool unpack =
      kind == V_STREAM_UNPACK_LEFT || kind == V_STREAM_UNPACK_RIGHT;

   int64_t slice = 1;
   if (vlog_has_value(v)) {
      slice = vlog_must_be_const(vlog_value(v));
      if (slice <= 0)
         fatal_at(vlog_loc(vlog_value(v)), "the slice size of a streaming "
                  "concatenation must be a positive integer");
   }

   const int nparams = vlog_params(v);
   mir_value_t *inputs LOCAL = xmalloc_array(nparams, sizeof(mir_value_t));

   int size = 0;
   for (int i = 0; i < nparams; i++) {
      inputs[i] = vlog_lower_rvalue(g, vlog_param(v, i));
      if (!mir_is_vector(g->mu, inputs[i]))
         fatal_at(vlog_loc(vlog_param(v, i)), "sorry, a value of this type "
                  "cannot be used in a streaming concatenation");

      const int part = mir_get_size(g->mu, mir_get_type(g->mu, inputs[i]));
      mir_type_t t_part = mir_vec4_type(g->mu, part, false);
      inputs[i] = mir_build_cast(g->mu, t_part, inputs[i]);
      size += part;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t type = mir_vec4_type(g->mu, size, false);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);

   mir_value_t value = inputs[0];
   if (nparams > 1) {
      value = vlog_lower_zero(g, type);
      for (int i = 0, pos = 0; i < nparams; i++) {
         value = mir_build_insert(g->mu, inputs[i], value,
                                  mir_const(g->mu, t_offset, pos));
         pos += mir_get_size(g->mu, mir_get_type(g->mu, inputs[i]));
      }
   }

   int width = size;
   if (!mir_is_null(context)) {
      switch (mir_get_class(g->mu, context)) {
      case MIR_TYPE_VEC2:
      case MIR_TYPE_VEC4:
         width = mir_get_size(g->mu, context);
         break;
      default:
         break;
      }
   }

   if (unpack && size < width)
      fatal_at(vlog_loc(v), "value has %d bits but the target streaming "
               "concatenation has %d", size, width);
   else if (!unpack && size > width)
      fatal_at(vlog_loc(v), "streaming concatenation has %d bits but the "
               "target has only %d", size, width);

   mir_type_t t_width = mir_vec4_type(g->mu, width, false);

   if (unpack && size > width)   // Bits are taken from the left
      value = mir_build_extract(g->mu, t_width, value, zero);

   if (kind == V_STREAM_LEFT)
      value = vlog_reverse_slices(g, value, slice, false);
   else if (kind == V_STREAM_UNPACK_LEFT)
      value = vlog_reverse_slices(g, value, slice, true);

   if (size < width)   // Filled with zeros at the right
      value = mir_build_insert(g->mu, value, vlog_lower_zero(g, t_width),
                               zero);

   return value;
}

static mir_value_t vlog_lower_method_call(vlog_gen_t *g, vlog_node_t v)
{
   // Built-in methods of enumerations, see 1800-2023 section 6.19.5

   vlog_node_t value = vlog_value(v);
   if (vlog_subkind(v) == V_METHOD_EVENT_TRIGGERED
       && vlog_is_event_member(value)) {
      mir_type_t type = mir_vec2_type(g->mu, 64, true);
      mir_value_t stamp = vlog_lower_as_type(g, value, type);
      mir_value_t result =
         vlog_string_op(g, OBJECT_TRIGGERED, type, 1, stamp);
      return mir_build_cast(g->mu, mir_vec2_type(g->mu, 1, false), result);
   }
   else if (vlog_subkind(v) == V_METHOD_EVENT_TRIGGERED) {
      // True until the end of the time step, see 1800-2023 section 15.5.3
      mir_value_t in_range;
      mir_value_t nets = vlog_lower_named_event(g, value, &in_range);
      mir_value_t last = mir_build_last_event(g->mu, nets, MIR_NULL_VALUE);
      mir_value_t zero = mir_const(g->mu, mir_time_type(g->mu), 0);
      mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_EQ, last, zero);
      mir_value_t test = mir_build_and(g->mu, cmp, in_range);

      mir_type_t type = mir_vec2_type(g->mu, 1, false);
      return mir_build_select(g->mu, type, test,
                              mir_const_vec(g->mu, type, 1, 0),
                              mir_const_vec(g->mu, type, 0, 0));
   }

   vlog_node_t dt = vlog_get_type(value);
   assert(vlog_kind(dt) == V_ENUM_DECL);

   const type_info_t *ti = vlog_type_info(g, dt);
   const int ndecls = vlog_decls(dt);

   int64_t step = 1;
   const vlog_method_t method = vlog_subkind(v);
   switch (method) {
   case V_METHOD_ENUM_FIRST:
      return vlog_lower_as_type(g, vlog_value(vlog_decl(dt, 0)), ti->type);
   case V_METHOD_ENUM_LAST:
      return vlog_lower_as_type(g, vlog_value(vlog_decl(dt, ndecls - 1)),
                                ti->type);
   case V_METHOD_ENUM_NUM:
      {
         mir_type_t t_integer = mir_vec4_type(g->mu, 32, true);
         return mir_const_vec(g->mu, t_integer, ndecls, 0);
      }
   case V_METHOD_ENUM_NEXT:
   case V_METHOD_ENUM_PREV:
      if (vlog_params(v) > 0 && !vlog_get_const(vlog_param(v, 0), &step))
         fatal_at(vlog_loc(vlog_param(v, 0)), "sorry, the argument of %pQ "
                  "must be a constant", vlog_ident(v));

      step = (uint32_t)step % ndecls;   // The argument is an int unsigned
      if (method == V_METHOD_ENUM_PREV)
         step = -step;
      if (step < 0)
         step += ndecls;
      break;
   case V_METHOD_ENUM_NAME:
      break;
   default:
      should_not_reach_here();
   }

   mir_value_t cur = vlog_lower_rvalue(g, value), result;
   mir_type_t t_cur = mir_get_type(g->mu, cur), type;

   if (method == V_METHOD_ENUM_NAME) {
      type = mir_vec4_type(g->mu, vlog_enum_name_width(dt), false);
      result = vlog_lower_zero(g, type);   // Empty if there is no such value
   }
   else {
      type = ti->type;
      result = vlog_lower_x(g, type);
   }

   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(dt, i);

      mir_value_t match;
      if (method == V_METHOD_ENUM_NAME) {
         ident_t id = vlog_ident(d);
         number_t name = number_from_string(istr(id), ident_len(id));
         match = vlog_lower_number(g, name, type);
      }
      else {
         vlog_node_t next = vlog_decl(dt, (i + step) % ndecls);
         match = vlog_lower_as_type(g, vlog_value(next), type);
      }

      mir_value_t key = vlog_lower_as_type(g, vlog_value(d), t_cur);
      mir_value_t eq =
         mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_cur, cur, key);

      result = mir_build_select(g->mu, type, vlog_lower_test(g, eq), match,
                                result);
   }

   return result;
}

static mir_value_t vlog_lower_queue_new(vlog_gen_t *g, vlog_node_t v)
{
   mir_type_t t_word = mir_vec2_type(g->mu, 64, true);
   mir_type_t t_offset = mir_offset_type(g->mu);

   const type_info_t *ti = vlog_type_info(g, vlog_type(v));

   mir_value_t arg;
   if (vlog_params(v) > 0) {
      mir_type_t t_int = mir_vec2_type(g->mu, 32, true);
      arg = vlog_lower_as_type(g, vlog_param(v, 0), t_int);
      arg = mir_build_cast(g->mu, t_word, arg);
   }
   else
      arg = mir_const_vec(g->mu, t_word, 0, 0);

   const bool is_mailbox = vlog_subkind(vlog_get_type(v)) == DT_MAILBOX;
   return vlog_string_op(g, QUEUE_NEW, ti->type, 2, arg,
                         mir_const(g->mu, t_offset, is_mailbox));
}

static uint64_t vlog_message_tag(vlog_gen_t *g, vlog_node_t v, mir_type_t type)
{
   // The type of a message is only checked for a mailbox without a type.
   // It does not matter if a vector has two or four states.

   LOCAL_TEXT_BUF tb = tb_new();

   vlog_node_t dt = vlog_value_type(v);
   while (dt != NULL && vlog_kind(dt) == V_TYPE_DECL)
      dt = vlog_type(dt);

   const vlog_kind_t kind = dt != NULL ? vlog_kind(dt) : V_DATA_TYPE;

   if (mir_is_string(g->mu, type))
      tb_cat(tb, "string");
   else if (mir_get_class(g->mu, type) == MIR_TYPE_REAL)
      tb_cat(tb, "real");
   else if (kind == V_ENUM_DECL || (dt != NULL && vlog_is_queue(dt))
            || (kind == V_STRUCT_DECL && !(vlog_flags(dt) & VLOG_F_PACKED)))
      vlog_type_name(dt, tb);
   else
      tb_printf(tb, "%d%s", mir_get_size(g->mu, type),
                mir_get_signed(g->mu, type) ? " signed" : "");

   uint64_t hash = UINT64_C(0xcbf29ce484222325);
   for (const char *p = tb_get(tb); *p; p++)
      hash = (hash ^ (unsigned char)*p) * UINT64_C(0x100000001b3);

   return hash >> 2;
}

static void vlog_lower_add_message(vlog_gen_t *g, mir_value_t value)
{
   mir_type_t type = mir_get_type(g->mu, value);
   mir_type_t t_offset = mir_offset_type(g->mu);

   if (mir_is_string(g->mu, type)
       || mir_get_class(g->mu, type) == MIR_TYPE_REAL) {
      vlog_string_op(g, QUEUE_ADD, t_offset, 1, value);
      return;
   }

   const int size = mir_get_size(g->mu, type);
   value = mir_build_cast(g->mu, mir_vec4_type(g->mu, size, false), value);

   for (int pos = 0; pos < size; pos += 64) {
      mir_type_t t_part = mir_vec4_type(g->mu, MIN(size - pos, 64), false);
      mir_value_t part = mir_build_extract(g->mu, t_part, value,
                                           mir_const(g->mu, t_offset, pos));
      vlog_string_op(g, QUEUE_ADD, t_offset, 1, part);
   }
}

static mir_value_t vlog_lower_get_message(vlog_gen_t *g, mir_type_t type)
{
   mir_type_t t_offset = mir_offset_type(g->mu);

   if (mir_is_string(g->mu, type)
       || mir_get_class(g->mu, type) == MIR_TYPE_REAL)
      return vlog_string_op(g, QUEUE_WORD, type, 1,
                            mir_const(g->mu, t_offset, 0));

   const int size = mir_get_size(g->mu, type);
   mir_type_t t_full = mir_vec4_type(g->mu, size, false);
   mir_value_t result = vlog_lower_zero(g, t_full);

   for (int pos = 0; pos < size; pos += 64) {
      mir_type_t t_part = mir_vec4_type(g->mu, MIN(size - pos, 64), false);
      mir_value_t part = vlog_string_op(g, QUEUE_WORD, t_part, 1,
                                        mir_const(g->mu, t_offset, pos / 64));
      if (size <= 64)
         result = part;
      else
         result = mir_build_insert(g->mu, part, result,
                                   mir_const(g->mu, t_offset, pos));
   }

   return mir_build_cast(g->mu, type, result);
}

static mir_value_t vlog_lower_queue_method(vlog_gen_t *g, vlog_node_t v)
{
   // Semaphores and mailboxes, see 1800-2023 sections 15.3 and 15.4

   mir_type_t t_int = mir_vec2_type(g->mu, 32, true);
   mir_type_t t_word = mir_vec2_type(g->mu, 64, true);
   mir_type_t t_offset = mir_offset_type(g->mu);

   const vlog_method_t method = vlog_subkind(v);
   const bool is_func = mir_get_kind(g->mu) == MIR_UNIT_FUNCTION;
   const bool blocking = !is_func && vlog_is_blocking_method(v);
   vlog_node_t target = vlog_method_target(v);

   if (method == V_METHOD_PROCESS_SELF) {
      const type_info_t *ti = vlog_type_info(g, vlog_get_type(v));
      return vlog_string_op(g, PROCESS_SELF, ti->type, 0);
   }

   mir_value_t queue = vlog_lower_rvalue(g, vlog_value(v));
   mir_value_t try = mir_const(g->mu, t_offset, !blocking);
   mir_value_t result;

   switch (method) {
   case V_METHOD_QUEUE_NUM:
      result = vlog_string_op(g, QUEUE_NUM, t_word, 1, queue);
      return mir_build_cast(g->mu, t_int, result);

   case V_METHOD_PROCESS_STATUS:
      result = vlog_string_op(g, PROCESS_STATUS, t_word, 1, queue);
      return mir_build_cast(g->mu, t_int, result);

   case V_METHOD_PROCESS_KILL:
      // Suspended forever if the active process was terminated, which is
      // not possible inside a function
      result = vlog_string_op(g, PROCESS_KILL, t_word, 2, queue,
                              mir_const(g->mu, t_offset, is_func));
      break;

   case V_METHOD_PROCESS_AWAIT:
      result = vlog_string_op(g, PROCESS_AWAIT, t_word, 1, queue);
      break;

   case V_METHOD_KEY_GET:
   case V_METHOD_KEY_TRY_GET:
   case V_METHOD_KEY_PUT:
      {
         mir_value_t keys;
         if (vlog_params(v) > 0) {
            keys = vlog_lower_as_type(g, vlog_param(v, 0), t_int);
            keys = mir_build_cast(g->mu, t_word, keys);
         }
         else
            keys = mir_const_vec(g->mu, t_word, 1, 0);

         const queue_op_t op =
            method == V_METHOD_KEY_PUT ? QUEUE_PUT_KEYS : QUEUE_GET_KEYS;
         result = vlog_string_op(g, op, t_word, 3, queue, keys, try);
      }
      break;

   default:
      {
         vlog_node_t dt = vlog_get_type(vlog_value(v)), p = vlog_param(v, 0);
         mir_type_t type = MIR_NULL_TYPE;
         if (vlog_has_value(dt))
            type = vlog_type_info(g, vlog_value(dt))->type;
         else if (target != NULL)
            type = vlog_type_info(g, vlog_get_type(p))->type;

         if (target == NULL) {
            mir_value_t value;
            if (mir_is_null(type) ? (vlog_is_string(p)
                                     || vlog_kind(p) == V_STRING)
                : mir_is_string(g->mu, type))
               value = vlog_lower_string(g, p);
            else if (mir_is_null(type))
               value = vlog_lower_rvalue(g, p);
            else
               value = vlog_lower_as_type(g, p, type);

            type = mir_get_type(g->mu, value);
            vlog_lower_add_message(g, value);
         }

         const uint64_t tag =
            vlog_has_value(dt) ? 0 : vlog_message_tag(g, p, type);
         mir_value_t id = mir_const(g->mu, t_offset, tag);

         queue_op_t op = QUEUE_GET;
         if (target == NULL)
            op = QUEUE_PUT;
         else if (method == V_METHOD_QUEUE_PEEK
                  || method == V_METHOD_QUEUE_TRY_PEEK)
            op = QUEUE_PEEK;

         result = vlog_string_op(g, op, t_word, 3, queue, id, try);

         if (target != NULL && !blocking) {
            mir_block_t get_bb = mir_add_block(g->mu);
            mir_block_t cont_bb = mir_add_block(g->mu);

            mir_value_t one = mir_const_vec(g->mu, t_word, 1, 0);
            mir_value_t eq = mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_word,
                                              result, one);
            mir_build_cond(g->mu, vlog_lower_test(g, eq), get_bb, cont_bb);

            mir_set_cursor(g->mu, get_bb, MIR_APPEND);
            vlog_assign_variable(g, target, vlog_lower_get_message(g, type),
                                 NULL);
            mir_build_jump(g->mu, cont_bb);

            mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
         }
         else if (target != NULL) {
            mir_block_t wait_bb = mir_add_block(g->mu);
            mir_block_t resume_bb = mir_add_block(g->mu);
            mir_block_t get_bb = mir_add_block(g->mu);

            mir_build_cond(g->mu, vlog_lower_test(g, result), get_bb, wait_bb);

            mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
            mir_build_wait(g->mu, resume_bb);

            mir_set_cursor(g->mu, resume_bb, MIR_APPEND);
            vlog_string_op(g, QUEUE_RESUME, t_offset, 0);
            mir_build_jump(g->mu, get_bb);

            mir_set_cursor(g->mu, get_bb, MIR_APPEND);
            vlog_assign_variable(g, target, vlog_lower_get_message(g, type),
                                 NULL);
            return mir_const_vec(g->mu, t_int, 1, 0);
         }
      }
      break;
   }

   if (blocking) {
      mir_block_t wait_bb = mir_add_block(g->mu);
      mir_block_t cont_bb = mir_add_block(g->mu);

      mir_build_cond(g->mu, vlog_lower_test(g, result), cont_bb, wait_bb);

      mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
      mir_build_wait(g->mu, cont_bb);

      mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
      return mir_const_vec(g->mu, t_int, 1, 0);
   }

   return mir_build_cast(g->mu, t_int, result);
}

static mir_value_t vlog_lower_string_index(vlog_gen_t *g, vlog_node_t v)
{
   // An index with unknown bits does not select any character

   mir_type_t t_int = mir_int_type(g->mu, INT32_MIN, INT32_MAX);
   mir_value_t value = vlog_lower_rvalue(g, v);
   mir_value_t index = vlog_lower_cast(g, t_int, value);
   if (!mir_is(g->mu, value, MIR_TYPE_VEC4))
      return index;

   return mir_build_select(g->mu, t_int, mir_build_defined(g->mu, value),
                           index, mir_const(g->mu, t_int, -1));
}

static mir_value_t vlog_lower_string_method(vlog_gen_t *g, vlog_node_t v)
{
   // See 1800-2023 section 6.16

   mir_type_t t_string = mir_vstring_type(g->mu);
   mir_type_t t_int = mir_vec2_type(g->mu, 32, true);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_double = mir_double_type(g->mu);

   const vlog_method_t method = vlog_subkind(v);

   mir_value_t args[3] = {};
   args[0] = vlog_lower_string(g, vlog_value(v));

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      switch (method) {
      case V_METHOD_STRING_COMPARE:
      case V_METHOD_STRING_ICOMPARE:
         args[i + 1] = vlog_lower_string(g, p);
         break;
      case V_METHOD_STRING_REALTOA:
         args[i + 1] = vlog_lower_as_type(g, p, t_double);
         break;
      case V_METHOD_STRING_PUTC:
         if (i == 1) {
            mir_type_t t_byte = mir_vec2_type(g->mu, 8, false);
            args[i + 1] = vlog_lower_as_type(g, p, t_byte);
            break;
         }
         // Fall-through
      default:
         if (i == 0 && (vlog_ident(v) == ident_new("getc[]")
                        || vlog_ident(v) == ident_new("putc[]")))
            args[i + 1] = vlog_lower_string_index(g, p);
         else
            args[i + 1] = vlog_lower_as_type(g, p, t_int);
         break;
      }
   }

   vstring_op_t op;
   mir_type_t type = t_int;
   int base = 10;
   switch (method) {
   case V_METHOD_STRING_LEN:
      op = VSTRING_LEN;
      break;
   case V_METHOD_STRING_GETC:
      op = VSTRING_GETC;
      type = mir_vec2_type(g->mu, 8, true);
      break;
   case V_METHOD_STRING_PUTC:
      op = VSTRING_PUTC;
      type = t_string;
      break;
   case V_METHOD_STRING_TOUPPER:
      op = VSTRING_UPPER;
      type = t_string;
      break;
   case V_METHOD_STRING_TOLOWER:
      op = VSTRING_LOWER;
      type = t_string;
      break;
   case V_METHOD_STRING_COMPARE:
      op = VSTRING_COMPARE;
      break;
   case V_METHOD_STRING_ICOMPARE:
      op = VSTRING_ICOMPARE;
      break;
   case V_METHOD_STRING_SUBSTR:
      op = VSTRING_SUBSTR;
      type = t_string;
      break;
   case V_METHOD_STRING_ATOREAL:
      op = VSTRING_PARSE_REAL;
      type = t_double;
      break;
   case V_METHOD_STRING_REALTOA:
      return vlog_string_op(g, VSTRING_FORMAT_REAL, t_string, 1, args[1]);
   case V_METHOD_STRING_ATOI:
   case V_METHOD_STRING_ATOHEX:
   case V_METHOD_STRING_ATOOCT:
   case V_METHOD_STRING_ATOBIN:
   case V_METHOD_STRING_ITOA:
   case V_METHOD_STRING_HEXTOA:
   case V_METHOD_STRING_OCTTOA:
   case V_METHOD_STRING_BINTOA:
      if (method == V_METHOD_STRING_ATOHEX || method == V_METHOD_STRING_HEXTOA)
         base = 16;
      else if (method == V_METHOD_STRING_ATOOCT
               || method == V_METHOD_STRING_OCTTOA)
         base = 8;
      else if (method == V_METHOD_STRING_ATOBIN
               || method == V_METHOD_STRING_BINTOA)
         base = 2;

      if (vlog_is_string_update(v))
         return vlog_string_op(g, VSTRING_FORMAT_INT, t_string, 2, args[1],
                               mir_const(g->mu, t_offset, base));
      else
         return vlog_string_op(g, VSTRING_PARSE_INT, t_int, 2, args[0],
                               mir_const(g->mu, t_offset, base));
   default:
      CANNOT_HANDLE(v);
   }

   return vlog_string_op(g, op, type, nparams + 1, args[0], args[1], args[2]);
}

static mir_value_t vlog_lower_string(vlog_gen_t *g, vlog_node_t v)
{
   // Evaluate an expression where a string is expected

   mir_type_t t_string = mir_vstring_type(g->mu);
   mir_type_t t_offset = mir_offset_type(g->mu);

   switch (vlog_kind(v)) {
   case V_STRING:
      {
         number_t n = vlog_number(v);
         const int nbytes = number_width(n) / 8;
         if (nbytes == 0)
            return mir_const_vec(g->mu, t_string, 0, 0);

         for (int i = nbytes; i > 0; i -= 8) {
            uint64_t bits = 0;
            const int count = MIN(i, 8);
            for (int j = 0; j < count; j++)
               bits = (bits << 8) | number_byte(n, i - j - 1);

            mir_type_t t_bits = mir_vec2_type(g->mu, count * 8, false);
            vlog_string_op(g, VSTRING_ADD_BITS, t_offset, 2,
                           mir_const_vec(g->mu, t_bits, bits, 0),
                           mir_const(g->mu, t_offset, count));
         }

         return vlog_string_finish(g);
      }
   case V_CONCAT:
      {
         const int nparams = vlog_params(v);
         mir_value_t *inputs LOCAL =
            xmalloc_array(nparams, sizeof(mir_value_t));

         for (int i = 0; i < nparams; i++) {
            vlog_node_t p = vlog_param(v, i);
            if (vlog_kind(p) == V_STRING || vlog_is_literal_concat(p))
               inputs[i] = vlog_lower_string(g, p);
            else
               inputs[i] = vlog_lower_rvalue(g, p);
         }

         mir_value_t repeat = MIR_NULL_VALUE;
         if (vlog_has_value(v))
            repeat = vlog_lower_cast(g, t_offset,
                                     vlog_lower_rvalue(g, vlog_value(v)));

         for (int i = 0; i < nparams; i++)
            vlog_string_append(g, inputs[i]);

         mir_value_t result = vlog_string_finish(g);

         if (mir_is_null(repeat))
            return result;

         vlog_string_op(g, VSTRING_ADD_STRING, t_offset, 2, result, repeat);
         return vlog_string_finish(g);
      }
   case V_COND_EXPR:
      {
         mir_value_t cond = vlog_lower_rvalue(g, vlog_value(v));
         mir_value_t test = vlog_lower_test(g, cond);

         mir_block_t left_bb = mir_add_block(g->mu);
         mir_block_t right_bb = mir_add_block(g->mu);
         mir_block_t merge_bb = mir_add_block(g->mu);

         mir_value_t var = mir_add_var(g->mu, t_string, MIR_NULL_STAMP,
                                       ident_uniq("arm"), MIR_VAR_TEMP);

         mir_build_cond(g->mu, test, left_bb, right_bb);

         mir_set_cursor(g->mu, left_bb, MIR_APPEND);
         mir_build_store(g->mu, var, vlog_lower_string(g, vlog_left(v)));
         mir_build_jump(g->mu, merge_bb);

         mir_set_cursor(g->mu, right_bb, MIR_APPEND);

         if (mir_is(g->mu, cond, MIR_TYPE_VEC4)) {
            // The result is an empty string if the condition is ambiguous
            // and the operands are different, see 1800-2023 section 11.4.11
            mir_value_t not =
               mir_build_unary(g->mu, MIR_VEC_LOG_NOT,
                               mir_get_type(g->mu, cond), cond);

            mir_block_t false_bb = mir_add_block(g->mu);
            mir_block_t unknown_bb = mir_add_block(g->mu);

            mir_build_cond(g->mu, vlog_lower_test(g, not), false_bb,
                           unknown_bb);

            mir_set_cursor(g->mu, unknown_bb, MIR_APPEND);

            mir_value_t left = vlog_lower_string(g, vlog_left(v));
            mir_value_t right = vlog_lower_string(g, vlog_right(v));
            mir_value_t equal =
               vlog_compare_strings(g, V_BINARY_LOG_EQ, left, right);
            mir_value_t empty = mir_const_vec(g->mu, t_string, 0, 0);
            mir_value_t merged =
               mir_build_select(g->mu, t_string, vlog_lower_test(g, equal),
                                left, empty);
            mir_build_store(g->mu, var, merged);
            mir_build_jump(g->mu, merge_bb);

            mir_set_cursor(g->mu, false_bb, MIR_APPEND);
         }

         mir_build_store(g->mu, var, vlog_lower_string(g, vlog_right(v)));
         mir_build_jump(g->mu, merge_bb);

         mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
         return mir_build_load(g->mu, var);
      }
   case V_MIN_TYP_MAX:
      return vlog_lower_string(g, vlog_value(v));
   case V_HIER_REF:
   case V_USER_FCALL:
      if (!vlog_is_string(v))   // Not known when this was analysed
         fatal_at(vlog_loc(v), "a cast is needed to convert this value to "
                  "a string");
      // Fall-through
   default:
      return vlog_lower_cast(g, t_string, vlog_lower_rvalue(g, v));
   }
}

static mir_value_t vlog_lower_copies(vlog_gen_t *g, mir_value_t part,
                                     int width, int repeat)
{
   // Join copies of a vector in a number of steps which only grows with
   // the logarithm of the count as each step makes a new vector

   if (repeat == 1)
      return part;

   mir_type_t type = mir_vec4_type(g->mu, width * repeat, false);

   if (width == 1) {
      // Sign extension copies the bit whatever its value is
      mir_type_t t_bit = mir_vec4_type(g->mu, 1, true);
      mir_type_t t_signed = mir_vec4_type(g->mu, repeat, true);
      mir_value_t bit = mir_build_cast(g->mu, t_bit, part);
      return mir_build_cast(g->mu, type, mir_build_cast(g->mu, t_signed, bit));
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   const int half = repeat / 2, odd = repeat % 2;

   mir_value_t low = vlog_lower_copies(g, part, width, half);
   mir_value_t result = mir_build_cast(g->mu, type, low);
   result = mir_build_insert(g->mu, low, result,
                             mir_const(g->mu, t_offset, odd * width));

   if (odd)
      result = mir_build_insert(g->mu, part, result,
                                mir_const(g->mu, t_offset, 0));

   return result;
}

static mir_value_t vlog_lower_expr(vlog_gen_t *g, vlog_node_t v,
                                   mir_type_t context)
{
   // The value of a constant does not have a location as otherwise a
   // debugger would stop at each case item for example
   const bool is_const = vlog_kind(v) == V_NUMBER;
   __attribute__((cleanup(_mir_pop_debug_info), unused))
   const mir_saved_loc_t old_loc =
      _mir_push_debug_info(g->mu, is_const ? &LOC_INVALID : vlog_loc(v));

   for (int i = 0; i < g->saved.count; i++) {
      if (g->saved.items[i].node == v)
         return vlog_widen_vector(g, g->saved.items[i].value, context);
   }

   if (vlog_is_dynamic(v))
      return vlog_lower_dynamic(g, v, false);
   else if (mir_is_string(g->mu, context))
      return vlog_lower_string(g, v);

   switch (vlog_kind(v)) {
   case V_CONCAT:
   case V_COND_EXPR:
      if (vlog_is_string(v))
         return vlog_widen_vector(g, vlog_lower_string(g, v), context);
      break;
   default:
      break;
   }

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_kind(vlog_ref(v)) == V_SPECPARAM) {
         // Specparams are always inlined
         return vlog_lower_with_context(g, vlog_value(vlog_ref(v)), context);
      }
      else if (vlog_ident(v) == ident_new("this@call")) {
         // Object of the call in the default value of an argument
         for (int i = g->saved.count - 1; i >= 0; i--) {
            if (g->saved.items[i].node == vlog_ref(v))
               return g->saved.items[i].value;
         }

         fatal_at(vlog_loc(v), "sorry, a member of the object cannot be used "
                  "in the default value of this argument");
      }
      // Fall-through
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      return vlog_widen_vector(g, vlog_lower_rvalue_select(g, v), context);
   case V_HIER_REF:
      {
         if (!vlog_has_ref(v))
            fatal_at(vlog_loc(v), "unbound hierarchical reference");

         return vlog_widen_vector(g, vlog_lower_rvalue_select(g, v), context);
      }
   case V_NUMBER:
   case V_STRING:
      return vlog_lower_number(g, vlog_number(v), context);
   case V_METHOD_CALL:
      {
         mir_value_t value;
         if (vlog_is_queue_method(v))
            value = vlog_lower_queue_method(g, v);
         else if (vlog_subkind(v) >= V_METHOD_STRING_LEN)
            value = vlog_lower_string_method(g, v);
         else {
            value = vlog_lower_method_call(g, v);
            if (vlog_subkind(v) == V_METHOD_ENUM_NAME
                && mir_is_null(context))
               value = vlog_lower_cast(g, mir_vstring_type(g->mu), value);
         }

         return vlog_widen_vector(g, value, context);
      }
   case V_BINARY:
      return vlog_lower_binary(g, v, context);
   case V_UNARY:
      return vlog_lower_unary(g, v, context);
   case V_SYS_FCALL:
      return vlog_widen_vector(g, vlog_lower_sys_fcall(g, v), context);
   case V_MIN_TYP_MAX:
      return vlog_lower_with_context(g, vlog_value(v), context);
   case V_CONCAT:
      {
         int size = 0, repeat = 1;
         const int nparams = vlog_params(v);
         mir_value_t *inputs LOCAL =
            xmalloc_array(nparams, sizeof(mir_value_t));

         for (int i = 0; i < nparams; i++) {
            inputs[i] = vlog_lower_rvalue(g, vlog_param(v, i));
            assert(mir_is_vector(g->mu, inputs[i]));

            mir_type_t part_type = mir_get_type(g->mu, inputs[i]);
            int part_size = mir_get_size(g->mu, part_type);

            if (mir_get_class(g->mu, part_type) != MIR_TYPE_VEC4) {
               mir_type_t t_vec4 = mir_vec4_type(g->mu, part_size, false);
               inputs[i] = mir_build_cast(g->mu, t_vec4, inputs[i]);
            }

            size += part_size;
         }

         if (vlog_has_value(v)) {
            int64_t cval = vlog_must_be_const(vlog_value(v));
            repeat = MAX(0, cval);
         }

         // Only one copy if it is repeated
         const int width = size;
         if (repeat == 0)
            size = 0;

         mir_type_t type = mir_vec4_type(g->mu, size, false);

         mir_value_t result;
         if (size <= 64)
            result = mir_const_vec(g->mu, type, 0, 0);
         else {
            mir_type_t t_bit = mir_vec4_type(g->mu, 1, false);
            mir_value_t zero = mir_const_vec(g->mu, t_bit, 0, 0);
            result = mir_build_cast(g->mu, type, zero);
         }

         mir_type_t t_offset = mir_offset_type(g->mu);

         for (int j = nparams - 1, pos = size; j >= 0 && repeat > 0; j--) {
            pos -= mir_get_size(g->mu, mir_get_type(g->mu, inputs[j]));
            result = mir_build_insert(g->mu, inputs[j], result,
                                      mir_const(g->mu, t_offset, pos));
         }

         if (repeat > 1)
            result = vlog_lower_copies(g, result, width, repeat);

         return vlog_widen_vector(g, result, context);
      }
   case V_STREAM:
      return vlog_lower_stream(g, v, context);
   case V_INSIDE:
      {
         vlog_node_t value = vlog_value(v);
         mir_value_t shared = vlog_lower_inside_shared(g, value);
         mir_value_t result = vlog_lower_inside(g, value, shared, v);
         return vlog_widen_vector(g, result, context);
      }
   case V_PREFIX:
   case V_POSTFIX:
      return vlog_widen_vector(g, vlog_lower_inc_dec(g, v), context);
   case V_COND_EXPR:
      {
         // See 1800-2023 section 11.4.11 for semantics

         vlog_node_t left_expr = vlog_left(v);
         vlog_node_t right_expr = vlog_right(v);

         mir_value_t value = vlog_lower_rvalue(g, vlog_value(v));

         const bool has_arrays =
            vlog_holds_arrays(left_expr) || vlog_holds_arrays(right_expr);
         if (has_arrays)
            vlog_check_condition(g, value);

         bool is_signed =
            vlog_is_signed(left_expr) && vlog_is_signed(right_expr);

         unsigned size = MAX(vlog_width(left_expr), vlog_width(right_expr));
         mir_type_t type;
         if (mir_is_null(context) && vlog_is_real_element(v))
            type = mir_double_type(g->mu);
         else if (mir_is_null(context))
            type = mir_vec4_type(g->mu, size, is_signed);
         else {
            mir_class_t class = mir_get_class(g->mu, context);
            if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4) {
               size = MAX(size, mir_get_size(g->mu, context));
               is_signed &= mir_get_signed(g->mu, context);
               type = mir_vec4_type(g->mu, size, is_signed);
            }
            else
               type = context;
         }

         // The bits of an address are never merged
         const bool is_handle =
            vlog_is_handle(left_expr) && vlog_is_handle(right_expr);
         if (is_handle)
            type = vlog_handle_type(g);

         const mir_class_t class = mir_get_class(g->mu, type);
         const bool merge_x = !has_arrays && mir_is(g->mu, value, MIR_TYPE_VEC4)
            && (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4);

         mir_value_t cmp;
         if (merge_x) {
            mir_type_t t_test = mir_get_type(g->mu, value);
            mir_value_t zero = vlog_lower_zero(g, t_test);
            cmp = mir_build_binary(g->mu, MIR_VEC_LOG_NEQ, t_test, value, zero);
         }
         else
            cmp = vlog_lower_test(g, value);

         mir_value_t left =
            vlog_lower_cond_arm(g, left_expr, type, is_signed, cmp, true);
         mir_value_t right =
            vlog_lower_cond_arm(g, right_expr, type, is_signed, cmp, false);

         if (merge_x && is_handle) {
            mir_type_t t_cmp = mir_get_type(g->mu, cmp);
            mir_value_t x = mir_const_vec(g->mu, t_cmp, 1, 1);
            mir_value_t is_x = vlog_lower_test(g,
               mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_cmp, cmp, x));
            mir_value_t same = vlog_lower_test(g,
               mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, left, right));
            mir_value_t other =
               mir_build_select(g->mu, type, same, left,
                                mir_const_vec(g->mu, type, 0, 0));
            mir_value_t result =
               mir_build_select(g->mu, type, vlog_lower_test(g, cmp),
                                left, right);
            return mir_build_select(g->mu, type, is_x, other, result);
         }
         else if (merge_x)
            return mir_build_ternary(g->mu, type, cmp, left, right);
         else
            return mir_build_select(g->mu, type, cmp, left, right);
      }
   case V_USER_FCALL:
      return vlog_widen_vector(g, vlog_lower_func_call(g, v), context);
   case V_REAL:
      {
         mir_type_t t_double = mir_double_type(g->mu);
         return mir_const_real(g->mu, t_double, vlog_dval(v));
      }
   case V_OP_ASSIGN:
      return vlog_widen_vector(g, vlog_lower_operator_assignment(g, v),
                               context);
   case V_CLASS_NEW:
      if (vlog_is_queue(v))
         return vlog_lower_queue_new(g, v);
      else {
         vlog_node_t class = vlog_get_type(v);
         mir_value_t context = vlog_scope_context(g, class);
         mir_value_t object =
            mir_build_protected_init(g->mu, vlog_class_context(g, class),
                                     context, MIR_NULL_VALUE, MIR_NULL_VALUE);
         return mir_build_cast(g->mu, vlog_handle_type(g), object);
      }
   case V_ARRAY_METHOD:
      return vlog_widen_vector(g, vlog_lower_array_method(g, v), context);
   case V_NULL:
      if (!vlog_has_type(v))
         fatal_at(vlog_loc(v), "sorry, null cannot be used here");
      else {
         const type_info_t *ti = vlog_type_info(g, vlog_type(v));
         return mir_const_vec(g->mu, ti->type, 0, 0);
      }
   case V_PATTERN_EXPR:
      return vlog_lower_pattern_expr(g, v, context);
   case V_CAST:
      {
         // The result is the value a variable of this type would have after
         // the operand is assigned to it, see 1800-2023 section 6.24.1
         mir_type_t type;
         if (vlog_subkind(v) == V_CAST_PATTERN)
            return vlog_lower_format_pattern(g, vlog_value(v));
         else if (vlog_subkind(v) == V_CAST_TYPE)
            type = vlog_type_info(g, vlog_type(v))->type;
         else {
            const bool issigned = vlog_is_signed(vlog_value(v));
            const int64_t width = vlog_must_be_const(vlog_left(v));
            type = mir_vec4_type(g->mu, width, issigned);
         }

         mir_value_t cast;
         if (mir_is_string(g->mu, type) && !vlog_is_string(vlog_value(v)))
            cast = vlog_lower_cast(g, type, vlog_lower_rvalue(g, vlog_value(v)));
         else
            cast = vlog_lower_as_type(g, vlog_value(v), type);

         if (vlog_subkind(v) == V_CAST_TYPE) {
            const type_info_t *ti = vlog_type_info(g, vlog_type(v));
            if (ti->twostate && ti->size > 64)
               cast = vlog_lower_known_bits(g, cast);
         }

         return vlog_widen_vector(g, cast, context);
      }
   default:
      CANNOT_HANDLE(v);
   }
}

static mir_value_t vlog_lower_with_context(vlog_gen_t *g, vlog_node_t v,
                                           mir_type_t context)
{
   const bool save_write = g->write;
   g->write = false;

   mir_value_t value = vlog_lower_expr(g, v, context);

   g->write = save_write;

   // Expressions with short real operands have double precision
   if (vlog_is_shortreal(g, mir_get_type(g->mu, value)))
      return mir_build_cast(g->mu, mir_real_type(g->mu, -DBL_MAX, DBL_MAX),
                            value);

   return value;
}

static mir_value_t vlog_lower_rvalue(vlog_gen_t *g, vlog_node_t v)
{
   return vlog_lower_with_context(g, v, MIR_NULL_TYPE);
}

static mir_value_t vlog_lower_time(vlog_gen_t *g, vlog_node_t v)
{
   mir_type_t t_time = mir_time_type(g->mu);

   if (vlog_kind(v) == V_NUMBER) {
      number_t num = vlog_number(v);
      if (!number_is_defined(num))
         return mir_const(g->mu, t_time, 0);

      return mir_const(g->mu, t_time, number_integer(num));
   }
   else {
      mir_value_t value = vlog_lower_rvalue(g, v);
      mir_value_t cast = vlog_lower_cast(g, t_time, value);

      if (!mir_is(g->mu, value, MIR_TYPE_VEC4))
         return cast;

      // A delay with an unknown or high-impedance value is treated as
      // zero, see IEEE 1800-2023 section 9.4.1
      mir_value_t known = mir_build_defined(g->mu, value);
      mir_value_t zero = mir_const(g->mu, t_time, 0);
      return mir_build_select(g->mu, t_time, known, cast, zero);
   }
}

static mir_value_t vlog_or_triggers(vlog_gen_t *g, int n, ...)
{
   va_list ap;
   va_start(ap, n);

   mir_value_t or = MIR_NULL_VALUE;
   for (int i = 0; i < n; i++) {
      mir_value_t t = va_arg(ap, mir_value_t);
      if (mir_is_null(t))
         continue;
      else if (mir_is_null(or))
         or = t;
      else
         or = mir_build_or_trigger(g->mu, or, t);
   }

   va_end(ap);
   return or;
}

static void vlog_lower_edge_fn(mir_unit_t *mu, vlog_edge_t edge)
{
   mir_type_t t_context = mir_context_type(mu, ident_new("dummy"));
   mir_type_t t_bool = mir_bool_type(mu);
   mir_type_t t_offset = mir_offset_type(mu);
   mir_type_t t_uint8 = mir_int_type(mu, 0, UINT8_MAX);
   mir_type_t t_logic = mir_vec4_type(mu, 1, false);
   mir_type_t t_signal = mir_signal_type(mu, t_uint8);

   mir_set_result(mu, t_bool);

   mir_add_param(mu, t_context, MIR_NULL_STAMP, ident_new("context"));
   mir_value_t nets = mir_add_param(mu, t_signal, MIR_NULL_STAMP,
                                    ident_new("arg"));

   mir_value_t cur_ptr = mir_build_resolved(mu, nets);
   mir_value_t cur_val = mir_build_load(mu, cur_ptr);
   mir_value_t cur_packed = mir_build_pack(mu, t_logic, cur_val);
   mir_value_t cur_cmp = mir_build_unpack(mu, cur_packed, 0, MIR_NULL_VALUE);

   mir_value_t last_ptr = mir_build_last_value(mu, nets);
   mir_value_t last_val = mir_build_load(mu, last_ptr);
   mir_value_t last_packed = mir_build_pack(mu, t_logic, last_val);
   mir_value_t last_cmp = mir_build_unpack(mu, last_packed, 0, MIR_NULL_VALUE);

   // Truth table from 1800-2023 section 9.4.2
   static const uint8_t table_entries[] = {
      NOEDGE,  POSEDGE, POSEDGE, POSEDGE,
      NEGEDGE, NOEDGE,  NEGEDGE, NEGEDGE,
      NEGEDGE, POSEDGE, NOEDGE,  NOEDGE,
      NEGEDGE, POSEDGE, NOEDGE,  NOEDGE,
   };

   mir_value_t tmp[ARRAY_LEN(table_entries)];
   for (int i = 0; i < ARRAY_LEN(table_entries); i++)
      tmp[i] = mir_const(mu, t_uint8, table_entries[i]);

   mir_type_t t_table = mir_carray_type(mu, ARRAY_LEN(table_entries), t_uint8);
   mir_value_t table = mir_const_array(mu, t_table, tmp, ARRAY_LEN(tmp));
   mir_value_t address = mir_build_address_of(mu, table);
   mir_value_t stride = mir_const(mu, t_offset, 4);

   mir_value_t args[2] = { last_cmp, cur_cmp };
   mir_value_t ptr = mir_build_table_ref(mu, address, stride, args, 2);
   mir_value_t entry = mir_build_load(mu, ptr);

   mir_value_t edge_val =
      mir_const(mu, t_uint8, edge == ANYEDGE ? NOEDGE : edge);
   mir_value_t cmp =
      mir_build_cmp(mu, edge == ANYEDGE ? MIR_CMP_NEQ : MIR_CMP_EQ,
                    entry, edge_val);
   mir_value_t count = mir_const(mu, t_offset, 1);
   mir_value_t event = mir_build_event_flag(mu, nets, count);
   mir_value_t and = mir_build_and(mu, cmp, event);

   mir_build_return(mu, and);

   mir_optimise(mu, MIR_PASS_O0);
}

static void vlog_lower_posedge_fn(mir_unit_t *mu, object_t *obj)
{
   vlog_lower_edge_fn(mu, POSEDGE);
}

static void vlog_lower_negedge_fn(mir_unit_t *mu, object_t *obj)
{
   vlog_lower_edge_fn(mu, NEGEDGE);
}

static void vlog_lower_anyedge_fn(mir_unit_t *mu, object_t *obj)
{
   vlog_lower_edge_fn(mu, ANYEDGE);
}

static bool is_select(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      return true;
   default:
      return false;
   }
}

typedef struct {
   vlog_gen_t *g;
   bool        result;
   hset_t     *prefixes;
} uses_shared_t;

static void vlog_uses_shared_cb(vlog_node_t v, void *context)
{
   uses_shared_t *us = context;

   if (us->result || !vlog_has_ref(v))
      return;
   else if (us->prefixes != NULL && hset_contains(us->prefixes, v))
      return;   // Only used when the wait starts

   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) != V_LOCAL_DECL && vlog_kind(d) != V_TF_PORT_DECL)
      return;

   int hops;
   mir_value_t var = mir_search_object(us->g->mu, d, &hops);
   if (mir_is_null(var) || (hops == 0 && mir_is_signal(us->g->mu, var)))
      return;

   us->result = hops > 0 || us->g->fork != NULL || vlog_is_shared(us->g, d);
}

static bool vlog_waits_by_test(vlog_gen_t *g, vlog_node_t v)
{
   // True if the value of the expression depends on objects which cannot
   // resume a process when they change.  This includes the variables of a
   // subroutine that are changed by another process of a fork statement.

   if (vlog_waits_for_objects(v))
      return true;

   uses_shared_t us = { .g = g, .prefixes = vlog_virtual_prefixes(v) };
   vlog_visit_only(v, vlog_uses_shared_cb, &us, V_REF);

   if (us.prefixes != NULL)
      hset_free(us.prefixes);

   return us.result;
}

static bool vlog_is_computed_event(vlog_gen_t *g, vlog_node_t v)
{
   // True if the value of the expression in an event control may be the
   // same after one of the objects used in it has changed

   assert(vlog_kind(v) == V_EVENT);

   vlog_node_t value = vlog_value(v);
   if (!vlog_is_dynamic(value) && !vlog_is_array(value)
       && vlog_waits_by_test(g, value))
      return true;

   switch (vlog_kind(value)) {
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      if (vlog_longest_static_prefix(value) == value)
         return false;
      else if (vlog_is_array(value))
         return false;   // Has no vector value
      else {
         vlog_node_t type = vlog_get_type(value);
         return type == NULL || vlog_kind(type) != V_DATA_TYPE
            || vlog_subkind(type) != DT_EVENT;
      }
   case V_UNARY:
   case V_BINARY:
   case V_COND_EXPR:
   case V_INSIDE:
   case V_CAST:
   case V_SYS_FCALL:
   case V_USER_FCALL:
   case V_CONCAT:
   case V_STREAM:
   case V_ARRAY_METHOD:
      return !vlog_is_array(value);
   case V_METHOD_CALL:
      return vlog_subkind(value) >= V_METHOD_STRING_LEN;
   default:
      return false;
   }
}

static bool vlog_lower_event_nets(vlog_gen_t *g, const vlog_select_t *select,
                                  mir_value_t *nets)
{
   // An index outside the range selects nothing, as in a design where the
   // first instance of a generate loop does not use element -1

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);

   int64_t count;
   if (mir_get_const(g->mu, select->count, &count)) {
      if (count == 0)
         return false;

      *nets = mir_build_array_ref(g->mu, select->obj, select->dst_offset);
   }
   else {
      mir_value_t valid =
         mir_build_cmp(g->mu, MIR_CMP_NEQ, select->count, zero);
      mir_value_t offset =
         mir_build_select(g->mu, t_offset, valid, select->dst_offset, zero);
      *nets = mir_build_array_ref(g->mu, select->obj, offset);
   }

   return true;
}

static mir_value_t vlog_watched_event(vlog_gen_t *g, vlog_node_t decl)
{
   // The event which is triggered by each change of a dynamic array has no
   // declaration

   int hops;
   mir_value_t var = mir_search_object(g->mu, vlog_loc(decl), &hops);
   assert(!mir_is_null(var));

   return mir_build_load(g->mu, mir_build_var_upref(g->mu, hops, var.id));
}

static void vlog_check_watch(vlog_node_t v)
{
   if (vlog_kind(v) == V_HIER_REF && vlog_is_handle_object(vlog_ref(v))
       && !vlog_is_virtual_ref(v))
      fatal_at(vlog_loc(v), "sorry, a process cannot wait for a change of a "
               "dynamic array in another instance");
}

static mir_value_t vlog_lower_trigger(vlog_gen_t *g, vlog_node_t v)
{
   const vlog_kind_t kind = vlog_kind(v);
   switch (kind) {
   case V_REF:
   case V_HIER_REF:
      {
         switch (vlog_kind(vlog_ref(v))) {
         case V_ENUM_NAME:
         case V_TYPE_DECL:
            return MIR_NULL_VALUE;
         case V_LOCAL_DECL:
            {
               int hops;
               mir_value_t var = mir_search_object(g->mu, vlog_ref(v), &hops);
               if (mir_is_null(var))
                  return MIR_NULL_VALUE;   // Iterator of an array method
            }
            // Fall-through
         case V_PORT_DECL:
         case V_NET_DECL:
         case V_VAR_DECL:
         case V_TF_PORT_DECL:
            {
               mir_type_t t_offset = mir_offset_type(g->mu);

               vlog_check_watch(v);

               if (vlog_is_watched(vlog_ref(v))) {
                  mir_value_t event = vlog_watched_event(g, vlog_ref(v));
                  mir_value_t one = mir_const(g->mu, t_offset, 1);
                  return mir_build_level_trigger(g->mu, event, one);
               }

               vlog_select_t lvalue = vlog_lower_select(g, v);
               mir_value_t count = mir_const(g->mu, t_offset, lvalue.size);

               if (!mir_is_signal(g->mu, lvalue.obj))
                  return MIR_NULL_VALUE;   // Local variable of a subprogram

               return mir_build_level_trigger(g->mu, lvalue.obj, count);
            }
         case V_PARAM_DECL:
         case V_LOCALPARAM:
         case V_SPECPARAM:
            return MIR_NULL_VALUE;
         default:
            CANNOT_HANDLE(v);
         }
      }
      break;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      {
         mir_value_t trigger = MIR_NULL_VALUE;
         vlog_node_t prefix = vlog_longest_static_prefix(v);
         if (prefix == v) {
            vlog_select_t lvalue = vlog_lower_select(g, v);

            if (!mir_is_signal(g->mu, lvalue.obj))
               return MIR_NULL_VALUE;   // Local variable of a subprogram

            mir_value_t nets;
            if (vlog_lower_event_nets(g, &lvalue, &nets))
               trigger = mir_build_level_trigger(g->mu, nets, lvalue.count);
         }
         else if (prefix != NULL)
            trigger = vlog_lower_trigger(g, prefix);

         // The prefix may also be a select with variable indexes
         for (vlog_node_t it = v; is_select(it); it = vlog_value(it)) {
            switch (vlog_kind(it)) {
            case V_BIT_SELECT:
               {
                  const int nparams = vlog_params(it);
                  for (int i = 0; i < nparams; i++) {
                     mir_value_t p = vlog_lower_trigger(g, vlog_param(it, i));
                     trigger = vlog_or_triggers(g, 2, trigger, p);
                  }
               }
               break;
            case V_PART_SELECT:
               {
                  mir_value_t left = vlog_lower_trigger(g, vlog_left(it));
                  trigger = vlog_or_triggers(g, 2, trigger, left);
               }
               break;
            default:
               break;
            }
         }

         return trigger;
      }
   case V_EVENT:
      {
         const v_event_kind_t kind = vlog_subkind(v);
         if (kind == V_EVENT_LEVEL || vlog_is_computed_event(g, v)
             || (kind == V_EVENT_EDGE && vlog_is_array(vlog_value(v))))
            return vlog_lower_trigger(g, vlog_value(v));
         else {
            vlog_select_t lvalue = vlog_lower_select(g, vlog_value(v));

            if (!mir_is_signal(g->mu, lvalue.obj))
               return MIR_NULL_VALUE;   // Local variable of a subprogram

            // Edges are detected only on the least significant bit of
            // the expression, see 1800-2023 section 9.4.2
            mir_type_t t_offset = mir_offset_type(g->mu);
            mir_value_t zero = mir_const(g->mu, t_offset, 0);
            mir_value_t in_range =
               mir_build_cmp(g->mu, MIR_CMP_NEQ, lvalue.count, zero);

            int64_t range_const;
            if (mir_get_const(g->mu, in_range, &range_const) && !range_const)
               return MIR_NULL_VALUE;

            mir_value_t lsb =
               mir_build_add(g->mu, t_offset, lvalue.dst_offset,
                             mir_const(g->mu, t_offset, lvalue.size - 1));
            mir_value_t offset =
               mir_build_select(g->mu, t_offset, in_range, lsb, zero);
            mir_value_t nets = mir_build_array_ref(g->mu, lvalue.obj, offset);

            ident_t func;
            switch (kind) {
            case V_EVENT_POSEDGE:
               func = ident_new("@posedge");
               mir_defer(mir_get_context(g->mu), func, NULL, MIR_UNIT_FUNCTION,
                         vlog_lower_posedge_fn, NULL);
               break;
            case V_EVENT_NEGEDGE:
               func = ident_new("@negedge");
               mir_defer(mir_get_context(g->mu), func, NULL, MIR_UNIT_FUNCTION,
                         vlog_lower_negedge_fn, NULL);
               break;
            case V_EVENT_EDGE:
               func = ident_new("@edge");
               mir_defer(mir_get_context(g->mu), func, NULL, MIR_UNIT_FUNCTION,
                         vlog_lower_anyedge_fn, NULL);
               break;
            default:
               should_not_reach_here();
            }

            mir_type_t t_context = mir_context_type(g->mu, func);
            mir_value_t context = mir_build_null(g->mu, t_context);
            mir_value_t args[] = { context, nets };
            return mir_build_function_trigger(g->mu, func, args, 2);
         }
      }
   case V_NUMBER:
   case V_REAL:
   case V_STRING:
   case V_NULL:
      return MIR_NULL_VALUE;
   case V_BINARY:
      {
         mir_value_t left = vlog_lower_trigger(g, vlog_left(v));
         mir_value_t right = vlog_lower_trigger(g, vlog_right(v));

         return vlog_or_triggers(g, 2, left, right);
      }
   case V_INSIDE:
   case V_METHOD_CALL:
   case V_ARRAY_METHOD:
      {
         mir_value_t trigger = vlog_lower_trigger(g, vlog_value(v));
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            mir_value_t p = vlog_lower_trigger(g, vlog_param(v, i));
            trigger = vlog_or_triggers(g, 2, trigger, p);
         }

         if (kind == V_ARRAY_METHOD && vlog_has_left(v)) {
            mir_value_t with = vlog_lower_trigger(g, vlog_left(v));
            trigger = vlog_or_triggers(g, 2, trigger, with);
         }

         return trigger;
      }
   case V_VALUE_RANGE:
      {
         mir_value_t left = vlog_lower_trigger(g, vlog_left(v));
         mir_value_t right = vlog_lower_trigger(g, vlog_right(v));
         return vlog_or_triggers(g, 2, left, right);
      }
   case V_EMPTY:
      return MIR_NULL_VALUE;
   case V_OP_ASSIGN:
      if (vlog_subkind(v) != V_ASSIGN_EQUALS) {
         mir_value_t target = vlog_lower_trigger(g, vlog_target(v));
         mir_value_t value = vlog_lower_trigger(g, vlog_value(v));
         return vlog_or_triggers(g, 2, target, value);
      }
      // Fall-through
   case V_UNARY:
   case V_CAST:
      return vlog_lower_trigger(g, vlog_value(v));
   case V_COND_EXPR:
      {
         mir_value_t value = vlog_lower_trigger(g, vlog_value(v));
         mir_value_t left = vlog_lower_trigger(g, vlog_left(v));
         mir_value_t right = vlog_lower_trigger(g, vlog_right(v));

         return vlog_or_triggers(g, 3, value, left, right);
      }
   case V_SYS_FCALL:
      if (vlog_is_type_query(vlog_subkind(v))) {
         // Argument is not evaluated but a dynamic array has a size
         if (vlog_params(v) > 0 && vlog_is_dynamic(vlog_param(v, 0)))
            return vlog_lower_trigger(g, vlog_param(v, 0));

         return MIR_NULL_VALUE;
      }
      // Fall-through
   case V_CONCAT:
   case V_STREAM:
   case V_USER_FCALL:
      {
         mir_value_t trigger = MIR_NULL_VALUE;
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            mir_value_t p = vlog_lower_trigger(g, vlog_param(v, i));
            trigger = vlog_or_triggers(g, 2, trigger, p);
         }

         return trigger;
      }
   case V_PATTERN_EXPR:
      {
         mir_value_t trigger = MIR_NULL_VALUE;
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t item = vlog_param(v, i);
            mir_value_t p = vlog_lower_trigger(g, vlog_right(item));
            trigger = vlog_or_triggers(g, 2, trigger, p);
         }

         return trigger;
      }
   default:
      CANNOT_HANDLE(v);
   }
}

static mir_value_t vlog_lower_trigger_var(vlog_gen_t *g, vlog_node_t v)
{
   assert(vlog_kind(v) == V_EVENT_CONTROL);

   int hops = 0;
   mir_value_t var = mir_search_object(g->mu, v, &hops);
   assert(mir_is_null(var) || hops == 0);

   if (!mir_is_null(var))
      return var;

   mir_value_t trigger = MIR_NULL_VALUE;

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      mir_value_t p = vlog_lower_trigger(g, vlog_param(v, i));
      trigger = vlog_or_triggers(g, 2, trigger, p);
   }

   if (mir_is_null(trigger))
      return MIR_NULL_VALUE;

   mir_type_t t_trigger = mir_trigger_type(g->mu);
   var = mir_add_var(g->mu, t_trigger, MIR_NULL_STAMP,
                     ident_uniq("trigger"), 0);
   mir_build_store(g->mu, var, trigger);

   mir_put_object(g->mu, v, var);
   return var;
}

static mir_value_t vlog_lower_iff(vlog_gen_t *g, vlog_node_t v)
{
   assert(vlog_kind(v) == V_EVENT);
   assert(vlog_params(v) > 0);

   return vlog_lower_test(g, vlog_lower_rvalue(g, vlog_param(v, 0)));
}

static vlog_node_t vlog_variable_event(vlog_node_t v)
{
   // Return the event control for the element of an array of named events in an event control
   // if it is selected with an index which is not constant

   assert(vlog_kind(v) == V_EVENT_CONTROL);

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) != V_EVENT || vlog_subkind(p) != V_EVENT_LEVEL)
         continue;

      vlog_node_t value = vlog_value(p);
      if (vlog_kind(value) != V_BIT_SELECT)
         continue;

      vlog_node_t type = vlog_get_type(value);
      if (type == NULL || vlog_kind(type) != V_DATA_TYPE
          || vlog_subkind(type) != DT_EVENT)
         continue;
      else if (vlog_longest_static_prefix(value) == value)
         continue;

      if (nparams > 1)
         fatal_at(vlog_loc(value), "sorry, an element of an array of named "
                  "events selected with a variable index cannot be used in "
                  "a list of events");

      return p;
   }

   return NULL;
}

static void vlog_lower_wait_variable_event(vlog_gen_t *g, vlog_node_t event)
{
   // Wait for the element that is selected when the wait starts and
   // select it again each time the index changes

   vlog_node_t v = vlog_value(event);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_bool = mir_bool_type(g->mu);
   mir_type_t t_trigger = mir_trigger_type(g->mu);

   mir_value_t one = mir_const(g->mu, t_offset, 1);

   mir_value_t trigger_var =
      mir_add_var(g->mu, t_trigger, MIR_NULL_STAMP, ident_uniq("trigger"), 0);
   mir_value_t range_var =
      mir_add_var(g->mu, t_bool, MIR_NULL_STAMP, ident_uniq("range"), 0);

   mir_block_t loop_bb = mir_add_block(g->mu);
   mir_block_t wait_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, loop_bb);

   mir_set_cursor(g->mu, loop_bb, MIR_APPEND);

   mir_value_t in_range;
   mir_value_t nets = vlog_lower_named_event(g, v, &in_range);

   mir_type_t t_signal = mir_get_type(g->mu, nets);
   mir_value_t nets_var =
      mir_add_var(g->mu, t_signal, MIR_NULL_STAMP, ident_uniq("event"), 0);

   mir_value_t trigger = mir_build_level_trigger(g->mu, nets, one);

   for (vlog_node_t it = v; is_select(it); it = vlog_value(it)) {
      if (vlog_kind(it) != V_BIT_SELECT)
         continue;

      const int nparams = vlog_params(it);
      for (int i = 0; i < nparams; i++) {
         mir_value_t p = vlog_lower_trigger(g, vlog_param(it, i));
         trigger = vlog_or_triggers(g, 2, trigger, p);
      }
   }

   mir_build_store(g->mu, nets_var, nets);
   mir_build_store(g->mu, range_var, in_range);
   mir_build_store(g->mu, trigger_var, trigger);

   mir_build_sched_event(g->mu, trigger, MIR_NULL_VALUE);
   mir_build_wait(g->mu, wait_bb);

   mir_set_cursor(g->mu, wait_bb, MIR_APPEND);

   mir_value_t old_trigger = mir_build_load(g->mu, trigger_var);
   mir_build_clear_event(g->mu, old_trigger, MIR_NULL_VALUE);

   mir_value_t old_nets = mir_build_load(g->mu, nets_var);
   mir_value_t last = mir_build_last_event(g->mu, old_nets, MIR_NULL_VALUE);
   mir_value_t zero = mir_const(g->mu, mir_time_type(g->mu), 0);
   mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_EQ, last, zero);
   mir_value_t old_range = mir_build_load(g->mu, range_var);
   mir_value_t test = mir_build_and(g->mu, cmp, old_range);

   if (vlog_params(event) > 0) {
      mir_block_t iff_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, test, iff_bb, loop_bb);

      mir_set_cursor(g->mu, iff_bb, MIR_APPEND);
      test = vlog_lower_iff(g, event);
   }

   mir_build_cond(g->mu, test, cont_bb, loop_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
}

static mir_value_t vlog_lower_event_value(vlog_gen_t *g, vlog_node_t v)
{
   mir_value_t value = vlog_lower_rvalue(g, vlog_value(v));

   if (vlog_subkind(v) != V_EVENT_LEVEL && mir_is_vector(g->mu, value)) {
      // Edges are detected only on the least significant bit
      mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
      return mir_build_cast(g->mu, t_logic, value);
   }

   return value;
}

static mir_value_t vlog_lower_event_test(vlog_gen_t *g, vlog_node_t v,
                                         mir_value_t old, mir_value_t new)
{
   if (!mir_is_vector(g->mu, new))
      return mir_build_cmp(g->mu, MIR_CMP_NEQ, old, new);

   mir_type_t type = mir_get_type(g->mu, new);
   mir_value_t change = vlog_lower_test(
      g, mir_build_binary(g->mu, MIR_VEC_CASE_NEQ, type, old, new));

   const v_event_kind_t kind = vlog_subkind(v);
   if (kind == V_EVENT_LEVEL)
      return change;

   // Any change to one or from zero is a positive edge and any change to
   // zero or from one is a negative edge, see 1800-2023 section 9.4.2
   mir_value_t zero = mir_const_vec(g->mu, type, 0, 0);
   mir_value_t one = mir_const_vec(g->mu, type, 1, 0);

   mir_value_t edge = MIR_NULL_VALUE;
   if (kind != V_EVENT_NEGEDGE) {
      mir_value_t to = vlog_lower_test(
         g, mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, new, one));
      mir_value_t from = vlog_lower_test(
         g, mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, old, zero));
      edge = mir_build_or(g->mu, to, from);
   }

   if (kind != V_EVENT_POSEDGE) {
      mir_value_t to = vlog_lower_test(
         g, mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, new, zero));
      mir_value_t from = vlog_lower_test(
         g, mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, old, one));
      mir_value_t neg = mir_build_or(g->mu, to, from);
      edge = mir_is_null(edge) ? neg : mir_build_or(g->mu, edge, neg);
   }

   return mir_build_and(g->mu, change, edge);
}

static mir_value_t vlog_lower_wait_flag(vlog_gen_t *g)
{
   // True after the first time the process was suspended by a statement

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t var = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP,
                                 ident_uniq("again"), 0);
   mir_build_store(g->mu, var, mir_const(g->mu, t_offset, 0));
   return var;
}

static void vlog_lower_wait_again(vlog_gen_t *g, mir_value_t trigger_var,
                                  mir_value_t again_var)
{
   // Suspend the process until the trigger, if any, has fired.  With a
   // flag it is also resumed after others may have changed an object.

   mir_type_t t_offset = mir_offset_type(g->mu);

   if (!mir_is_null(again_var)) {
      vlog_string_op(g, OBJECT_WAIT, t_offset, 1,
                     mir_build_load(g->mu, again_var));
      mir_build_store(g->mu, again_var, mir_const(g->mu, t_offset, 1));
   }

   if (!mir_is_null(trigger_var)) {
      mir_value_t enable = mir_build_load(g->mu, trigger_var);
      mir_build_sched_event(g->mu, enable, MIR_NULL_VALUE);
   }

   mir_block_t wait_bb = mir_add_block(g->mu);
   mir_build_wait(g->mu, wait_bb);

   mir_set_cursor(g->mu, wait_bb, MIR_APPEND);

   if (!mir_is_null(trigger_var)) {
      mir_value_t disable = mir_build_load(g->mu, trigger_var);
      mir_build_clear_event(g->mu, disable, MIR_NULL_VALUE);
   }

   if (!mir_is_null(again_var))
      vlog_string_op(g, OBJECT_RESUME, t_offset, 0);
}

static void vlog_hold_value(vlog_gen_t *g, vlog_node_t v, saved_list_t *held)
{
   mir_value_t value = vlog_lower_rvalue(g, v);
   const saved_value_t new = {
      v, mir_add_var(g->mu, mir_get_type(g->mu, value), MIR_NULL_STAMP,
                     ident_uniq("held"), 0)
   };
   mir_build_store(g->mu, new.value, value);
   APUSH(*held, new);
}

static void vlog_hold_event(vlog_gen_t *g, vlog_node_t v, saved_list_t *held)
{
   // The process waits for the event of the object which is selected when
   // the wait starts

   v = vlog_value(v);
   if (!vlog_is_event_member(v))
      return;

   for (; vlog_kind(v) == V_BIT_SELECT; v = vlog_value(v)) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++)
         vlog_hold_value(g, vlog_param(v, i), held);
   }

   vlog_hold_value(g, vlog_value(v), held);
}

static void vlog_use_held(vlog_gen_t *g, const saved_list_t *held)
{
   for (int i = 0; i < held->count; i++) {
      const saved_value_t *h = &(held->items[i]);
      const saved_value_t new = { h->node, mir_build_load(g->mu, h->value) };
      APUSH(g->saved, new);
   }
}

static bool vlog_lower_wait_computed_event(vlog_gen_t *g, vlog_node_t v)
{
   // Wait until the value of an expression changes and not just the value
   // of one of its operands, and until the condition after "iff" is true
   // when the event happens, see 1800-2023 section 9.4.2

   assert(vlog_kind(v) == V_EVENT_CONTROL);

   const int nparams = vlog_params(v);

   bool objects = false;
   int ntests = 0;
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      objects |= vlog_waits_by_test(g, vlog_value(p));
      if (vlog_is_computed_event(g, p) || vlog_params(p) > 0)
         ntests++;
   }

   if (ntests == 0)
      return false;

   mir_value_t trigger_var = vlog_lower_trigger_var(g, v);
   if (mir_is_null(trigger_var) && !objects)
      return false;

   mir_value_t again_var =
      objects ? vlog_lower_wait_flag(g) : MIR_NULL_VALUE;

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_trigger = mir_trigger_type(g->mu);

   // Previous value of a computed event or number of times the trigger of
   // an event with a condition has fired
   mir_value_t *vars LOCAL = xmalloc_array(nparams, sizeof(mir_value_t));
   mir_value_t *triggers LOCAL = xmalloc_array(nparams, sizeof(mir_value_t));
   mir_value_t *changes LOCAL = xmalloc_array(nparams, sizeof(mir_value_t));
   mir_value_t other = MIR_NULL_VALUE;

   const int nsaved = g->saved.count;
   saved_list_t held = AINIT;

   for (int i = 0; i < nparams; i++)
      vlog_hold_event(g, vlog_param(v, i), &held);

   vlog_use_held(g, &held);

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      vars[i] = triggers[i] = changes[i] = MIR_NULL_VALUE;

      if (vlog_is_computed_event(g, p)) {
         mir_value_t value = vlog_lower_event_value(g, p);
         vars[i] = mir_add_var(g->mu, mir_get_type(g->mu, value),
                               MIR_NULL_STAMP, ident_uniq("event"), 0);
         mir_build_store(g->mu, vars[i], value);
      }
      else if (vlog_params(p) > 0) {
         mir_value_t trigger = vlog_lower_trigger(g, p);
         if (mir_is_null(trigger))
            continue;   // Never happens

         triggers[i] = mir_add_var(g->mu, t_trigger, MIR_NULL_STAMP,
                                   ident_uniq("trigger"), 0);
         mir_build_store(g->mu, triggers[i], trigger);

         vars[i] = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP,
                               ident_uniq("count"), 0);
         mir_build_store(g->mu, vars[i],
                         mir_build_trigger_count(g->mu, trigger));
      }
      else
         other = vlog_or_triggers(g, 2, other, vlog_lower_trigger(g, p));
   }

   // The other events in the list always resume the process
   mir_value_t other_var = MIR_NULL_VALUE, count_var = MIR_NULL_VALUE;
   if (!mir_is_null(other)) {
      other_var = mir_add_var(g->mu, t_trigger, MIR_NULL_STAMP,
                              ident_uniq("trigger"), 0);
      mir_build_store(g->mu, other_var, other);

      count_var = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP,
                              ident_uniq("count"), 0);
      mir_build_store(g->mu, count_var, mir_build_trigger_count(g->mu, other));
   }

   mir_block_t loop_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, loop_bb);

   mir_set_cursor(g->mu, loop_bb, MIR_APPEND);

   ATRIM(g->saved, nsaved);

   vlog_lower_wait_again(g, trigger_var, again_var);

   vlog_use_held(g, &held);

   mir_value_t test = MIR_NULL_VALUE;
   if (!mir_is_null(other)) {
      mir_value_t trigger = mir_build_load(g->mu, other_var);
      mir_value_t old = mir_build_load(g->mu, count_var);
      mir_value_t count = mir_build_trigger_count(g->mu, trigger);
      test = mir_build_cmp(g->mu, MIR_CMP_NEQ, old, count);
   }

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (mir_is_null(vars[i]))
         continue;

      mir_value_t change;
      if (mir_is_null(triggers[i]) && vlog_waits_by_test(g, vlog_value(p))) {
         // There is no event while the object is null
         mir_type_t t_bool = mir_bool_type(g->mu);
         mir_value_t change_var =
            mir_add_var(g->mu, t_bool, MIR_NULL_STAMP, ident_uniq("change"),
                        0);
         mir_build_store(g->mu, change_var, mir_const(g->mu, t_bool, 0));

         const mir_block_t save_bb = g->null_bb;
         mir_block_t next_bb = g->null_bb = mir_add_block(g->mu);

         mir_value_t new = vlog_lower_event_value(g, p);

         g->null_bb = save_bb;

         mir_value_t old = mir_build_load(g->mu, vars[i]);
         mir_build_store(g->mu, change_var,
                         vlog_lower_event_test(g, p, old, new));
         mir_build_store(g->mu, vars[i], new);
         mir_build_jump(g->mu, next_bb);

         mir_set_cursor(g->mu, next_bb, MIR_APPEND);
         change = mir_build_load(g->mu, change_var);
      }
      else if (mir_is_null(triggers[i])) {
         mir_value_t new = vlog_lower_event_value(g, p);
         mir_value_t old = mir_build_load(g->mu, vars[i]);
         change = vlog_lower_event_test(g, p, old, new);
         mir_build_store(g->mu, vars[i], new);
      }
      else {
         mir_value_t trigger = mir_build_load(g->mu, triggers[i]);
         mir_value_t new = mir_build_trigger_count(g->mu, trigger);
         mir_value_t old = mir_build_load(g->mu, vars[i]);
         change = mir_build_cmp(g->mu, MIR_CMP_NEQ, old, new);
         mir_build_store(g->mu, vars[i], new);
      }

      if (vlog_params(p) > 0)
         changes[i] = change;
      else if (mir_is_null(test))
         test = change;
      else
         test = mir_build_or(g->mu, test, change);
   }

   ATRIM(g->saved, nsaved);

   // Evaluate a condition only if its event has happened
   for (int i = 0; i < nparams; i++) {
      if (mir_is_null(changes[i]))
         continue;

      if (!mir_is_null(test)) {
         mir_block_t next_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, test, cont_bb, next_bb);
         mir_set_cursor(g->mu, next_bb, MIR_APPEND);
      }

      mir_block_t iff_bb = mir_add_block(g->mu);
      mir_block_t skip_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, changes[i], iff_bb, skip_bb);

      mir_set_cursor(g->mu, iff_bb, MIR_APPEND);
      mir_build_cond(g->mu, vlog_lower_iff(g, vlog_param(v, i)),
                     cont_bb, skip_bb);

      mir_set_cursor(g->mu, skip_bb, MIR_APPEND);
      test = MIR_NULL_VALUE;
   }

   if (mir_is_null(test))
      mir_build_jump(g->mu, loop_bb);
   else
      mir_build_cond(g->mu, test, cont_bb, loop_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
   ACLEAR(held);
   return true;
}

static void vlog_lower_timing(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   vlog_node_t ctrl = vlog_value(v);
   switch (vlog_kind(ctrl)) {
   case V_DELAY_CONTROL:
      {
         mir_value_t cast = vlog_lower_time(g, vlog_value(ctrl));

         int64_t dconst;
         if (mir_get_const(g->mu, cast, &dconst) && dconst == 0)
            mir_build_sched_inactive(g->mu);
         else
            mir_build_sched_process(g->mu, cast);

         mir_block_t wait_bb = mir_add_block(g->mu);
         mir_build_wait(g->mu, wait_bb);

         mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
      }
      break;
   case V_EVENT_CONTROL:
      {
         vlog_node_t variable = vlog_variable_event(ctrl);
         if (variable != NULL) {
            vlog_lower_wait_variable_event(g, variable);
            break;
         }
         else if (vlog_lower_wait_computed_event(g, ctrl))
            break;

         mir_value_t trigger_var = MIR_NULL_VALUE;
         if (ctrl != g->armed)
            trigger_var = vlog_lower_trigger_var(g, ctrl);

         if (!mir_is_null(trigger_var)) {
            mir_value_t trigger = mir_build_load(g->mu, trigger_var);
            mir_build_sched_event(g->mu, trigger, MIR_NULL_VALUE);
         }

         mir_block_t wait_bb = mir_add_block(g->mu);
         mir_build_wait(g->mu, wait_bb);

         mir_set_cursor(g->mu, wait_bb, MIR_APPEND);

         if (!mir_is_null(trigger_var)) {
            mir_value_t trigger = mir_build_load(g->mu, trigger_var);
            mir_build_clear_event(g->mu, trigger, MIR_NULL_VALUE);
         }
      }
      break;
   default:
      CANNOT_HANDLE(ctrl);
   }

   if (ctrl == g->skipped) {
      mir_build_jump(g->mu, g->first);
      mir_set_cursor(g->mu, g->first, MIR_APPEND);
   }

   vlog_lower_stmts(g, v, gs);
}

static bool vlog_has_mixed_members(vlog_gen_t *g, vlog_node_t v)
{
   // True for an unpacked structure with both two-state and four-state
   // members which have different default values or with members which
   // have an initial value

   if (vlog_has_dynamic_dims(v))
      return false;

   vlog_node_t type = vlog_get_type(v);
   if (vlog_kind(type) == V_DATA_TYPE && vlog_has_type(type))
      return vlog_is_array(type) && vlog_has_mixed_members(g, vlog_type(type));
   else if (vlog_kind(type) != V_STRUCT_DECL
            || (vlog_flags(type) & VLOG_F_PACKED))
      return false;

   const bool twostate = vlog_type_info(g, type)->twostate;

   const int ndecls = vlog_decls(type);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(type, i);
      if (vlog_has_value(d)
          || (!twostate && vlog_decl_info(g, d)->twostate)
          || vlog_has_mixed_members(g, vlog_type(d)))
         return true;
   }

   return false;
}

static mir_value_t vlog_lower_type_default(vlog_gen_t *g, vlog_node_t v)
{
   const type_info_t *ti = vlog_type_info(g, v);

   if (!vlog_has_mixed_members(g, v))
      return vlog_lower_default_value(g, ti);

   vlog_node_t type = vlog_get_type(v);
   if (vlog_kind(type) == V_DATA_TYPE) {
      mir_value_t elem = vlog_lower_type_default(g, vlog_type(type));
      const unsigned size = mir_get_size(g->mu, mir_get_type(g->mu, elem));
      return vlog_repeat_vector(g, ti->type, elem, ti->size / size);
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t result = vlog_lower_x(g, ti->type);

   const int ndecls = vlog_decls(type);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(type, i), dt = vlog_type(d);
      const type_info_t *mti = vlog_element_info(g, dt);
      const unsigned size = mti->size;

      mir_value_t value;
      if (vlog_has_value(d))   // See 1800-2023 section 7.2.2
         value = vlog_lower_initial_value(g, d, vlog_value(d), mti);
      else
         value = !mir_is_null(mti->real) ? vlog_lower_default_value(g, mti)
            : vlog_lower_type_default(g, dt);

      mir_type_t t_part = vlog_slice_type(g, ti->type, size, false);
      result = mir_build_insert(g->mu, mir_build_cast(g->mu, t_part, value),
                                result,
                                mir_const(g->mu, t_offset,
                                          vlog_member_offset(type, d)));
   }

   return result;
}

static mir_value_t vlog_lower_default_value(vlog_gen_t *g,
                                            const type_info_t *ti)
{
   switch (mir_get_class(g->mu, ti->type)) {
   case MIR_TYPE_VEC2:
   case MIR_TYPE_VEC4:
      if (ti->twostate || opt_get_int(OPT_INIT_ZERO))
         return vlog_lower_zero(g, ti->type);
      else
         return vlog_lower_x(g, ti->type);
   case MIR_TYPE_REAL:
      return mir_const_real(g->mu, ti->type, 0.0);
   default:
      should_not_reach_here();
   }
}

static void vlog_lower_blocking_assignment(vlog_gen_t *g, vlog_node_t v)
{
   if (vlog_has_delay(v)) {
      vlog_node_t delay = vlog_delay(v);
      assert(vlog_kind(delay) == V_DELAY_CONTROL);

      mir_build_sched_process(g->mu, vlog_lower_time(g, vlog_value(delay)));

      mir_block_t delay_bb = mir_add_block(g->mu);
      mir_build_wait(g->mu, delay_bb);

      mir_set_cursor(g->mu, delay_bb, MIR_APPEND);
   }

   vlog_assign_variable(g, vlog_target(v), MIR_NULL_VALUE, vlog_value(v));
}

static void vlog_lower_force(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);

   mir_type_t type;
   mir_class_t class = MIR_TYPE_VEC4;
   unsigned nlvalues = 1, targetsz = 0;
   vlog_select_t lvalue1, *lvalues = &lvalue1;
   if (vlog_kind(target) == V_CONCAT) {
      nlvalues = vlog_count_lvalues(target);
      lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));

      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, NULL, &index);
      assert(index == nlvalues);

      for (int i = 0; i < nlvalues; i++)
         targetsz += lvalues[i].size;

      type = mir_vec4_type(g->mu, targetsz, false);
   }
   else {
      lvalue1 = vlog_lower_select(g, target);
      targetsz = lvalue1.size;
      class = mir_get_class(g->mu, lvalue1.type);
      type = vlog_target_type(g, target, &lvalue1);
   }

   mir_value_t unpacked;
   if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4) {
      vlog_node_t rhs = vlog_value(v);
      vlog_check_array_size(target, rhs);
      mir_type_t context = vlog_assign_context(g, type, rhs);
      mir_value_t value = vlog_lower_with_context(g, rhs, context);
      mir_value_t resize = vlog_lower_assign_cast(g, target, type, value);
      if (nlvalues == 1)
         resize = vlog_stored_value(g, &lvalue1, resize);
      assert(mir_is_vector(g->mu, resize));

      mir_value_t tmp = MIR_NULL_VALUE;
      if (targetsz > 1) {
         mir_type_t t_elem = mir_logic_type(g->mu);
         mir_type_t t_array = mir_carray_type(g->mu, targetsz, t_elem);
         tmp = vlog_get_temp(g, t_array);
      }

      const uint8_t strength = vlog_is_net(target) ? ST_STRONG : 0;
      unpacked = mir_build_unpack(g->mu, resize, strength, tmp);
   }
   else {
      mir_value_t value =
         vlog_lower_with_context(g, vlog_value(v), lvalues[0].type);
      unpacked = vlog_lower_cast(g, lvalues[0].type, value);
   }

   const int site = vlog_kind(v) == V_FORCE ? vlog_ival(v) : FORCE_SITE_ASSIGN;
   mir_value_t context = MIR_NULL_VALUE;
   if (site != 0)
      context = mir_build_context_upref(g->mu, 1);

   mir_type_t t_offset = mir_offset_type(g->mu);
   for (int i = 0, offset = 0; i < nlvalues;
        offset += lvalues[i].size, i++) {
      mir_value_t nets = mir_build_array_ref(g->mu, lvalues[i].obj,
                                             lvalues[i].dst_offset);

      mir_block_t merge_bb = MIR_NULL_BLOCK;

      int64_t count_const;
      if (mir_get_const(g->mu, lvalues[i].count, &count_const)) {
         if (count_const == 0) {
            mir_comment(g->mu, "Out-of-range force");
            continue;
         }
      }
      else {
         mir_block_t guarded_bb = mir_add_block(g->mu);
         merge_bb = mir_add_block(g->mu);

         mir_value_t overlaps = mir_build_cmp(g->mu, MIR_CMP_NEQ,
                                              lvalues[i].count,
                                              mir_const(g->mu, t_offset, 0));
         mir_build_cond(g->mu, overlaps, guarded_bb, merge_bb);

         mir_set_cursor(g->mu, guarded_bb, MIR_APPEND);
      }

      mir_value_t values = unpacked;
      if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4) {
         mir_value_t pos = mir_build_add(g->mu, t_offset,
                                         mir_const(g->mu, t_offset, offset),
                                         lvalues[i].src_offset);
         values = vlog_element_ref(g, unpacked, pos);
      }

      if (site == 0)
         mir_build_force_signal(g->mu, nets, lvalues[i].count, values);
      else
         mir_build_force_follow(g->mu, nets, lvalues[i].count, values, context,
                                mir_const(g->mu, t_offset, site));

      if (!mir_is_null(merge_bb)) {
         mir_build_jump(g->mu, merge_bb);
         mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
      }
   }
}

static void vlog_lower_release(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);

   unsigned nlvalues = 1;
   vlog_select_t lvalue1, *lvalues = &lvalue1;
   vlog_node_t node1 = target, *nodes = &node1;
   if (vlog_kind(target) == V_CONCAT) {
      nlvalues = vlog_count_lvalues(target);
      lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));
      nodes = xmalloc_array(nlvalues, sizeof(vlog_node_t));

      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, nodes, &index);
      assert(index == nlvalues);
   }
   else
      lvalue1 = vlog_lower_select(g, target);

   mir_type_t t_offset = mir_offset_type(g->mu);

   for (int i = 0; i < nlvalues; i++) {
      mir_value_t nets = mir_build_array_ref(g->mu, lvalues[i].obj,
                                             lvalues[i].dst_offset);

      mir_block_t merge_bb = MIR_NULL_BLOCK;

      int64_t count_const;
      if (mir_get_const(g->mu, lvalues[i].count, &count_const)) {
         if (count_const == 0) {
            mir_comment(g->mu, "Out-of-range release");
            continue;
         }
      }
      else {
         mir_block_t guarded_bb = mir_add_block(g->mu);
         merge_bb = mir_add_block(g->mu);

         mir_value_t overlaps = mir_build_cmp(g->mu, MIR_CMP_NEQ,
                                              lvalues[i].count,
                                              mir_const(g->mu, t_offset, 0));
         mir_build_cond(g->mu, overlaps, guarded_bb, merge_bb);

         mir_set_cursor(g->mu, guarded_bb, MIR_APPEND);
      }

      release_mode_t mode = RELEASE_RETAIN;
      if (vlog_kind(v) == V_DEASSIGN)
         mode = RELEASE_DEASSIGN;
      else if (vlog_is_net(nodes[i]))
         mode = RELEASE_RECOMPUTE;

      mir_build_release_signal(g->mu, nets, lvalues[i].count, mir_enum(mode));

      if (!mir_is_null(merge_bb)) {
         mir_build_jump(g->mu, merge_bb);
         mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
      }
   }
}

static mir_value_t vlog_lower_after(vlog_gen_t *g, vlog_node_t delay)
{
   assert(vlog_kind(delay) == V_DELAY_CONTROL);
   return vlog_lower_time(g, vlog_value(delay));
}

static void vlog_lower_non_blocking_assignment(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t target = vlog_target(v);

   vlog_check_virtual_value(target, vlog_value(v));

   mir_type_t type;
   mir_class_t class = MIR_TYPE_VEC4;
   unsigned nlvalues = 1, targetsz = 0;
   vlog_select_t lvalue1, *lvalues = &lvalue1;
   if (vlog_kind(target) == V_CONCAT) {
      nlvalues = vlog_count_lvalues(target);
      lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));

      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, NULL, &index);
      assert(index == nlvalues);

      for (int i = 0; i < nlvalues; i++)
         targetsz += lvalues[i].size;

      type = mir_vec4_type(g->mu, targetsz, false);
   }
   else {
      lvalue1 = vlog_lower_select(g, target);
      targetsz = lvalue1.size;
      class = mir_get_class(g->mu, lvalue1.type);
      type = vlog_target_type(g, target, &lvalue1);
   }

   mir_type_t t_time = mir_time_type(g->mu);
   mir_type_t t_offset = mir_offset_type(g->mu);

   mir_value_t after = mir_const(g->mu, t_time, 0), unpacked;
   if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4) {
      vlog_node_t rhs = vlog_value(v);
      vlog_check_array_size(target, rhs);
      mir_type_t context = vlog_assign_context(g, type, rhs);
      mir_value_t value = vlog_lower_with_context(g, rhs, context);
      mir_value_t resize = vlog_lower_assign_cast(g, target, type, value);
      if (nlvalues == 1)
         resize = vlog_stored_value(g, &lvalue1, resize);
      assert(mir_is_vector(g->mu, resize));

      // The delay may have side effects that use the temporary variable
      if (vlog_has_delay(v))
         after = vlog_lower_after(g, vlog_delay(v));

      mir_value_t tmp = MIR_NULL_VALUE;
      if (targetsz > 1) {
         mir_type_t t_elem = mir_logic_type(g->mu);
         mir_type_t t_array = mir_carray_type(g->mu, targetsz, t_elem);
         tmp = vlog_get_temp(g, t_array);
      }

      const uint8_t strength = vlog_is_net(target) ? ST_STRONG : 0;
      unpacked = mir_build_unpack(g->mu, resize, strength, tmp);
   }
   else {
      mir_value_t value =
         vlog_lower_with_context(g, vlog_value(v), lvalues[0].type);
      unpacked = vlog_lower_cast(g, lvalues[0].type, value);

      if (vlog_has_delay(v))
         after = vlog_lower_after(g, vlog_delay(v));
   }

   for (int i = 0, offset = 0; i < nlvalues;
        offset += lvalues[i].size, i++) {
      mir_value_t nets = mir_build_array_ref(g->mu, lvalues[i].obj,
                                             lvalues[i].dst_offset);

      mir_block_t merge_bb = MIR_NULL_BLOCK;

      int64_t count_const;
      if (mir_get_const(g->mu, lvalues[i].count, &count_const)) {
         if (count_const == 0) {
            mir_comment(g->mu, "Out-of-range assignment");
            continue;
         }
      }
      else {
         mir_block_t guarded_bb = mir_add_block(g->mu);
         merge_bb = mir_add_block(g->mu);

         mir_value_t overlaps = mir_build_cmp(g->mu, MIR_CMP_NEQ,
                                              lvalues[i].count,
                                              mir_const(g->mu, t_offset, 0));
         mir_build_cond(g->mu, overlaps, guarded_bb, merge_bb);

         mir_set_cursor(g->mu, guarded_bb, MIR_APPEND);
      }

      if (class == MIR_TYPE_VEC2 || class == MIR_TYPE_VEC4) {
         mir_value_t pos = mir_build_add(g->mu, t_offset,
                                         mir_const(g->mu, t_offset, offset),
                                         lvalues[i].src_offset);
         mir_value_t src = vlog_element_ref(g, unpacked, pos);
         mir_build_sched_deposit(g->mu, nets, lvalues[i].count, src, after);
      }
      else
         mir_build_sched_deposit(g->mu, nets, lvalues[i].count,
                                 unpacked, after);

      if (!mir_is_null(merge_bb)) {
         mir_build_jump(g->mu, merge_bb);
         mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
      }
   }
}

static vlog_node_t vlog_overlap_check(vlog_gen_t *g, vlog_node_t last)
{
   // Returns the assertion added by the parser to the else branch or
   // default item if more than one match must be reported

   const int nstmts = last == NULL ? 0 : vlog_stmts(last);
   if (nstmts == 0 || g->constfunc || opt_get_int(OPT_NO_UNIQUE))
      return NULL;

   vlog_node_t s = vlog_stmt(last, nstmts - 1);
   if (vlog_kind(s) != V_ASSERT || vlog_subkind(s) == V_ASSERT_PRIORITY)
      return NULL;

   return vlog_subkind(s) >= V_ASSERT_UNIQUE ? s : NULL;
}

static mir_value_t *vlog_lower_later_tests(vlog_gen_t *g,
                                           const mir_value_t *tests, int count)
{
   // For each test the logical or of those which follow it

   mir_value_t *later = xcalloc_array(count, sizeof(mir_value_t));
   mir_value_t any = MIR_NULL_VALUE;
   for (int i = count - 1; i >= 0; i--) {
      later[i] = any;

      if (mir_is_null(tests[i]))
         continue;   // Default item
      else if (mir_is_null(any))
         any = tests[i];
      else
         any = mir_build_or(g->mu, any, tests[i]);
   }

   return later;
}

static void vlog_lower_overlap(vlog_gen_t *g, vlog_node_t check,
                               mir_value_t more)
{
   // Report a violation if any of the following tests is also true

   if (mir_is_null(more))
      return;

   mir_block_t fail_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);

   mir_build_cond(g->mu, more, fail_bb, cont_bb);

   mir_set_cursor(g->mu, fail_bb, MIR_APPEND);
   vlog_lower_unique_fail(g, check, UNIQUE_OVERLAP);
   mir_build_jump(g->mu, cont_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
}

static void vlog_find_object_cb(vlog_node_t v, void *context)
{
   bool *found = context;

   switch (vlog_kind(v)) {
   case V_MEMBER_REF:
      *found |= vlog_is_class_member(v);
      break;
   case V_BIT_SELECT:
      *found |= vlog_has_assoc_select(v);
      break;
   case V_METHOD_CALL:
   case V_ARRAY_METHOD:
      *found = true;
      break;
   case V_USER_FCALL:
      *found |= vlog_has_ref(v) && (vlog_flags(vlog_ref(v)) & VLOG_F_METHOD);
      break;
   default:
      break;
   }
}

static mir_value_t *vlog_lower_all_conds(vlog_gen_t *g, vlog_node_t v)
{
   // Evaluate all the conditions of a unique if before the first branch,
   // see 1800-2023 section 12.4.2.  This is not done if an earlier
   // condition may test that an object exists which a later one uses.

   const int nconds = vlog_conds(v);

   int ntests = 0;
   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);
      if (!vlog_has_value(c))
         continue;
      else if (vlog_has_side_effects(vlog_value(c))) {
         bool found = false;
         vlog_visit(vlog_value(c), vlog_find_object_cb, &found);
         if (found)
            return NULL;
      }

      ntests++;
   }

   if (ntests < 2)
      return NULL;

   mir_value_t *tests = xcalloc_array(nconds, sizeof(mir_value_t));
   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);
      if (vlog_has_value(c))
         tests[i] = vlog_lower_test(g, vlog_lower_rvalue(g, vlog_value(c)));
      else
         tests[i] = MIR_NULL_VALUE;
   }

   return tests;
}

static void vlog_lower_if(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   mir_block_t exit_bb = MIR_NULL_BLOCK;

   const int nconds = vlog_conds(v);
   vlog_node_t last = vlog_cond(v, nconds - 1);
   vlog_node_t check =
      vlog_has_value(last) ? NULL : vlog_overlap_check(g, last);
   mir_value_t *tests LOCAL =
      check != NULL ? vlog_lower_all_conds(g, v) : NULL;
   mir_value_t *later LOCAL =
      tests != NULL ? vlog_lower_later_tests(g, tests, nconds) : NULL;

   for (int i = 0; i < nconds; i++) {
      vlog_node_t c = vlog_cond(v, i);
      mir_block_t next_bb = MIR_NULL_BLOCK;

      if (vlog_has_value(c)) {
         if (i > 0)
            mir_set_loc(g->mu, vlog_loc(vlog_value(c)));   // The else if

         mir_value_t cmp;
         if (tests != NULL)
            cmp = tests[i];
         else
            cmp = vlog_lower_test(g, vlog_lower_rvalue(g, vlog_value(c)));

         mir_block_t btrue = mir_add_block(g->mu);

         if (i == nconds - 1) {
            if (mir_is_null(exit_bb))
               exit_bb = mir_add_block(g->mu);
            next_bb = exit_bb;
         }
         else
            next_bb = mir_add_block(g->mu);

         mir_build_cond(g->mu, cmp, btrue, next_bb);

         mir_set_cursor(g->mu, btrue, MIR_APPEND);

         if (later != NULL)
            vlog_lower_overlap(g, check, later[i]);
      }

      vlog_lower_stmts(g, c, gs);

      if (!mir_block_finished(g->mu, MIR_NULL_BLOCK)) {
         if (mir_is_null(exit_bb))
            exit_bb = mir_add_block(g->mu);
         mir_build_jump(g->mu, exit_bb);
      }

      if (mir_is_null(next_bb))
         break;

      mir_set_cursor(g->mu, next_bb, MIR_APPEND);
   }

   if (!mir_is_null(exit_bb))
      mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
}

static void vlog_lower_forever(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   mir_block_t body_bb = mir_add_block(g->mu);
   mir_build_jump(g->mu, body_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   loop_info_t loop = { .next_bb = body_bb };
   gen_stack_t this = vlog_push_loop(gs, &loop);

   vlog_lower_stmts(g, v, &this);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, body_bb);

   if (!mir_is_null(loop.exit_bb))
      mir_set_cursor(g->mu, loop.exit_bb, MIR_APPEND);
}

static void vlog_lower_repeat(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   mir_type_t t_count = mir_int_type(g->mu, INT64_MIN, INT64_MAX);
   mir_value_t i_var = mir_add_var(g->mu, t_count, MIR_NULL_STAMP,
                                   ident_uniq("i"), 0);
   mir_value_t zero = mir_const(g->mu, t_count, 0);
   mir_build_store(g->mu, i_var, zero);

   mir_value_t limit_var = mir_add_var(g->mu, t_count, MIR_NULL_STAMP,
                                       ident_uniq("limit"), MIR_VAR_CONST);

   mir_value_t rvalue = vlog_lower_rvalue(g, vlog_value(v));
   mir_value_t limit = vlog_lower_cast(g, t_count, rvalue);

   if (mir_is_vector(g->mu, rvalue)) {
      mir_type_t type = mir_get_type(g->mu, rvalue);
      const int size = mir_get_size(g->mu, type);
      const bool is_signed = mir_get_signed(g->mu, type);
      if (size > 64 || (size == 64 && !is_signed)) {
         // This many iterations will never finish
         mir_type_t t_high = vlog_slice_type(g, type, size - 63, false);
         mir_value_t pos = mir_const(g->mu, mir_offset_type(g->mu), 0);
         mir_value_t high = mir_build_extract(g->mu, t_high, rvalue, pos);
         limit = mir_build_select(g->mu, t_count, vlog_lower_test(g, high),
                                  mir_const(g->mu, t_count, INT64_MAX), limit);

         if (is_signed) {
            mir_type_t t_bit = vlog_slice_type(g, type, 1, false);
            mir_value_t sign = mir_build_extract(g->mu, t_bit, rvalue, pos);
            limit = mir_build_select(g->mu, t_count, vlog_lower_test(g, sign),
                                     zero, limit);
         }
      }
   }

   if (mir_is(g->mu, rvalue, MIR_TYPE_VEC4)) {
      // An unknown or high-impedance count is treated as zero, see
      // 1800-2023 section 12.7.2
      mir_value_t known = mir_build_defined(g->mu, rvalue);
      limit = mir_build_select(g->mu, t_count, known, limit, zero);
   }

   mir_build_store(g->mu, limit_var, limit);

   mir_value_t enter = mir_build_cmp(g->mu, MIR_CMP_LT, zero, limit);

   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, enter, body_bb, cont_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   loop_info_t loop = { .next_bb = next_bb, .exit_bb = cont_bb };
   gen_stack_t this = vlog_push_loop(gs, &loop);

   vlog_lower_stmts(g, v, &this);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, next_bb);

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);

   mir_value_t i_val = mir_build_load(g->mu, i_var);
   mir_value_t one = mir_const(g->mu, t_count, 1);
   mir_value_t next = mir_build_add(g->mu, t_count, i_val, one);
   mir_build_store(g->mu, i_var, next);

   mir_value_t limit_load = mir_build_load(g->mu, limit_var);
   mir_value_t done = mir_build_cmp(g->mu, MIR_CMP_LT, next, limit_load);
   mir_build_cond(g->mu, done, body_bb, cont_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
}

static void vlog_lower_while(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   mir_block_t test_bb = mir_add_block(g->mu);
   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, test_bb, MIR_APPEND);

   mir_value_t rvalue = vlog_lower_rvalue(g, vlog_value(v));
   mir_value_t test = vlog_lower_test(g, rvalue);
   mir_build_cond(g->mu, test, body_bb, cont_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   loop_info_t loop = { .next_bb = test_bb, .exit_bb = cont_bb };
   gen_stack_t this = vlog_push_loop(gs, &loop);

   vlog_lower_stmts(g, v, &this);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
}

static void vlog_lower_do_while(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t test_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, body_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   loop_info_t loop = { .next_bb = test_bb, .exit_bb = cont_bb };
   gen_stack_t this = vlog_push_loop(gs, &loop);

   vlog_lower_stmts(g, v, &this);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, test_bb, MIR_APPEND);

   mir_value_t rvalue = vlog_lower_rvalue(g, vlog_value(v));
   mir_value_t test = vlog_lower_test(g, rvalue);
   mir_build_cond(g->mu, test, body_bb, cont_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
}

static void vlog_lower_foreach_string(vlog_gen_t *g, vlog_node_t v,
                                      const type_info_t *ti,
                                      mir_block_t exit_bb, gen_stack_t *gs)
{
   // The number of characters is not known until the loop is executed

   mir_value_t var = vlog_add_local(g, vlog_decl(v, 0), ti, 1, 0);

   mir_build_store(g->mu, var, mir_const_vec(g->mu, ti->type, 0, 0));

   mir_block_t test_bb = mir_add_block(g->mu);
   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, test_bb, MIR_APPEND);

   mir_value_t str = vlog_lower_string(g, vlog_value(v));
   mir_value_t len = vlog_string_op(g, VSTRING_LEN, ti->type, 1, str);
   mir_value_t cmp = mir_build_binary(g->mu, MIR_VEC_LT, ti->type,
                                      mir_build_load(g->mu, var), len);
   mir_build_cond(g->mu, vlog_lower_test(g, cmp), body_bb, exit_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   loop_info_t loop = { .next_bb = next_bb, .exit_bb = exit_bb };
   gen_stack_t this = vlog_push_loop(gs, &loop);

   vlog_lower_stmts(g, v, &this);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, next_bb);

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);

   mir_value_t next =
      mir_build_binary(g->mu, MIR_VEC_ADD, ti->type,
                       mir_build_load(g->mu, var),
                       mir_const_vec(g->mu, ti->type, 1, 0));
   mir_build_store(g->mu, var, next);
   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
}

static void vlog_lower_foreach_dim(vlog_gen_t *g, vlog_node_t v, int nth,
                                   mir_block_t exit_bb, gen_stack_t *gs);

static mir_value_t vlog_foreach_handle(vlog_gen_t *g, vlog_node_t v, int nth)
{
   // Array for a dimension of a foreach loop with the current values of the
   // variables for the other dimensions

   vlog_node_t value = vlog_value(v);
   vlog_select_t select = vlog_lower_select(g, value);

   if (nth > 0) {
      mir_value_t *indexes LOCAL = xmalloc_array(nth, sizeof(mir_value_t));
      for (int i = 0; i < nth; i++) {
         vlog_node_t outer = vlog_decl(v, i);
         if (vlog_kind(outer) == V_EMPTY)
            fatal_at(vlog_loc(v), "sorry, a dimension before that of a "
                     "dynamic array or queue must have a loop variable");

         indexes[i] = mir_build_load(g->mu, vlog_get_local(g, outer));
      }

      vlog_select_elements(g, value, indexes, nth, &select);
   }

   return vlog_valid_handle(g, &select, vlog_load_handle(g, &select));
}

static void vlog_lower_foreach_assoc(vlog_gen_t *g, vlog_node_t v, int nth,
                                     mir_block_t exit_bb, gen_stack_t *gs)
{
   // Elements may be added or removed by the statements in the loop

   vlog_node_t d = vlog_decl(v, nth), dim = vlog_get_dim(vlog_value(v), nth);
   const type_info_t *ti = vlog_decl_info(g, d);

   if (!vlog_has_type(dim))
      fatal_at(vlog_loc(d), "a foreach loop cannot be used with a wildcard "
               "index");

   // The variable has the default type if the declaration of the array was
   // not known
   if (!mir_equals(ti->type, vlog_type_info(g, vlog_type(dim))->type))
      fatal_at(vlog_loc(d), "sorry, a foreach loop cannot be used with an "
               "associative array in another instance if the index does not "
               "have type 'int'");

   vlog_add_local(g, d, ti, 1, 0);

   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);
   mir_block_t first_bb = mir_add_block(g->mu);
   mir_block_t step_bb = mir_add_block(g->mu);
   mir_block_t done_bb = nth == 0 ? exit_bb : mir_add_block(g->mu);

   mir_value_t key;
   mir_value_t found =
      vlog_step_key(g, dim, vlog_foreach_handle(g, v, nth), ASSOC_FIRST_KEY,
                    MIR_NULL_VALUE, &key);
   mir_build_cond(g->mu, found, first_bb, done_bb);

   mir_set_cursor(g->mu, first_bb, MIR_APPEND);
   mir_build_store(g->mu, vlog_get_local(g, d), key);
   mir_build_jump(g->mu, body_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   if (nth + 1 == vlog_decls(v)) {
      loop_info_t loop = { .next_bb = next_bb, .exit_bb = exit_bb };
      gen_stack_t this = vlog_push_loop(gs, &loop);

      vlog_lower_stmts(g, v, &this);
   }
   else
      vlog_lower_foreach_dim(g, v, nth + 1, exit_bb, gs);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, next_bb);

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);

   mir_value_t cur = mir_build_load(g->mu, vlog_get_local(g, d));
   found = vlog_step_key(g, dim, vlog_foreach_handle(g, v, nth),
                         ASSOC_NEXT_KEY, cur, &key);
   mir_build_cond(g->mu, found, step_bb, done_bb);

   mir_set_cursor(g->mu, step_bb, MIR_APPEND);
   mir_build_store(g->mu, vlog_get_local(g, d), key);
   mir_build_jump(g->mu, body_bb);

   mir_set_cursor(g->mu, done_bb, MIR_APPEND);
}

static void vlog_lower_foreach_dynamic(vlog_gen_t *g, vlog_node_t v, int nth,
                                       mir_block_t exit_bb, gen_stack_t *gs)
{
   // The size may be changed by the statements in the loop and may be
   // different for each index of the other dimensions

   vlog_node_t d = vlog_decl(v, nth);
   const type_info_t *ti = vlog_decl_info(g, d);

   mir_value_t var = vlog_add_local(g, d, ti, 1, 0);
   mir_build_store(g->mu, var, mir_const_vec(g->mu, ti->type, 0, 0));

   mir_block_t test_bb = mir_add_block(g->mu);
   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);
   mir_block_t done_bb = nth == 0 ? exit_bb : mir_add_block(g->mu);

   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, test_bb, MIR_APPEND);

   mir_value_t handle = vlog_foreach_handle(g, v, nth);
   mir_value_t size = vlog_int_value(g, vlog_array_count(g, handle));
   mir_value_t cur = mir_build_load(g->mu, vlog_get_local(g, d));
   mir_value_t cmp = mir_build_binary(g->mu, MIR_VEC_LT, ti->type, cur,
                                      mir_build_cast(g->mu, ti->type, size));
   mir_build_cond(g->mu, vlog_lower_test(g, cmp), body_bb, done_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   if (nth + 1 == vlog_decls(v)) {
      loop_info_t loop = { .next_bb = next_bb, .exit_bb = exit_bb };
      gen_stack_t this = vlog_push_loop(gs, &loop);

      vlog_lower_stmts(g, v, &this);
   }
   else
      vlog_lower_foreach_dim(g, v, nth + 1, exit_bb, gs);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, next_bb);

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);

   mir_value_t ptr = vlog_get_local(g, d);
   mir_value_t next =
      mir_build_binary(g->mu, MIR_VEC_ADD, ti->type,
                       mir_build_load(g->mu, ptr),
                       mir_const_vec(g->mu, ti->type, 1, 0));
   mir_build_store(g->mu, ptr, next);
   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, done_bb, MIR_APPEND);
}

static void vlog_lower_foreach_dim(vlog_gen_t *g, vlog_node_t v, int nth,
                                   mir_block_t exit_bb, gen_stack_t *gs)
{
   vlog_node_t d = vlog_decl(v, nth);
   const bool innermost = nth + 1 == vlog_decls(v);

   if (vlog_kind(d) == V_EMPTY) {
      assert(!innermost);
      vlog_lower_foreach_dim(g, v, nth + 1, exit_bb, gs);
      return;
   }

   const type_info_t *ti = vlog_decl_info(g, d);

   if (vlog_is_string(vlog_value(v))) {
      vlog_lower_foreach_string(g, v, ti, exit_bb, gs);
      return;
   }

   vlog_node_t value = vlog_value(v), dim = vlog_get_dim(value, nth);
   if (dim != NULL && vlog_is_assoc_dim(dim)) {
      vlog_lower_foreach_assoc(g, v, nth, exit_bb, gs);
      return;
   }
   else if (dim != NULL && vlog_is_dynamic_dim(dim)) {
      vlog_lower_foreach_dynamic(g, v, nth, exit_bb, gs);
      return;
   }

   int64_t left, right;
   if (dim == NULL) {   // Packed structure
      vlog_node_t type = vlog_get_type(value);
      while (type != NULL && vlog_has_dynamic_dims(type))
         type = vlog_type(type);

      while (type != NULL && vlog_kind(type) == V_DATA_TYPE
             && vlog_has_type(type))
         type = vlog_type(type);

      left = (type != NULL ? vlog_bits(type) : vlog_width(value)) - 1;
      right = 0;
   }
   else if (!vlog_bounds(dim, &left, &right))
      fatal_at(vlog_loc(dim), "array bounds are not constant");

   mir_value_t var = vlog_add_local(g, d, ti, 1, 0);

   mir_build_store(g->mu, var, mir_const_vec(g->mu, ti->type, left, 0));

   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);
   mir_block_t step_bb = mir_add_block(g->mu);
   mir_block_t done_bb = nth == 0 ? exit_bb : mir_add_block(g->mu);

   mir_build_jump(g->mu, body_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   if (innermost) {
      loop_info_t loop = { .next_bb = next_bb, .exit_bb = exit_bb };
      gen_stack_t this = vlog_push_loop(gs, &loop);

      vlog_lower_stmts(g, v, &this);
   }
   else
      vlog_lower_foreach_dim(g, v, nth + 1, exit_bb, gs);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, next_bb);

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);

   mir_value_t cur = mir_build_load(g->mu, var);
   mir_value_t last = mir_const_vec(g->mu, ti->type, right, 0);
   mir_value_t cmp =
      mir_build_binary(g->mu, MIR_VEC_LOG_EQ, ti->type, cur, last);
   mir_build_cond(g->mu, vlog_lower_test(g, cmp), done_bb, step_bb);

   mir_set_cursor(g->mu, step_bb, MIR_APPEND);

   mir_vec_op_t op = left <= right ? MIR_VEC_ADD : MIR_VEC_SUB;
   mir_value_t one = mir_const_vec(g->mu, ti->type, 1, 0);
   mir_value_t next = mir_build_binary(g->mu, op, ti->type, cur, one);
   mir_build_store(g->mu, var, next);
   mir_build_jump(g->mu, body_bb);

   mir_set_cursor(g->mu, done_bb, MIR_APPEND);
}

static void vlog_lower_foreach(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   // The loop variables correspond to the dimensions from left to right
   // with the last changing most rapidly, see 1800-2023 section 12.7.3

   mir_block_t exit_bb = mir_add_block(g->mu);

   vlog_lower_foreach_dim(g, v, 0, exit_bb, gs);

   if (mir_equals(mir_get_cursor(g->mu, NULL), exit_bb))
      return;

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, exit_bb);

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
}

static void vlog_lower_for_loop(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   mir_comment(g->mu, "Begin for loop");

   vlog_node_t init = vlog_left(v);
   assert(vlog_kind(init) == V_FOR_INIT);

   vlog_lower_locals(g, init);
   vlog_lower_stmts(g, init, gs);

   mir_block_t body_bb = mir_add_block(g->mu);
   mir_block_t step_bb = mir_add_block(g->mu);
   mir_block_t test_bb = mir_add_block(g->mu);
   mir_block_t exit_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, test_bb, MIR_APPEND);

   mir_comment(g->mu, "For loop test");

   if (vlog_has_value(v)) {
      mir_value_t expr = vlog_lower_rvalue(g, vlog_value(v));
      mir_value_t test = vlog_lower_test(g, expr);
      mir_build_cond(g->mu, test, body_bb, exit_bb);
   }
   else
      mir_build_jump(g->mu, body_bb);

   mir_set_cursor(g->mu, body_bb, MIR_APPEND);

   mir_comment(g->mu, "For loop body");

   loop_info_t loop = { .next_bb = step_bb, .exit_bb = exit_bb };
   gen_stack_t this = vlog_push_loop(gs, &loop);

   vlog_lower_stmts(g, v, &this);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, step_bb);

   mir_set_cursor(g->mu, step_bb, MIR_APPEND);

   mir_comment(g->mu, "For loop step");

   vlog_node_t step = vlog_right(v);
   assert(vlog_kind(step) == V_FOR_STEP);

   const int nstmts = vlog_stmts(step);
   for (int i = 0; i < nstmts; i++)
      vlog_lower_rvalue(g, vlog_stmt(step, i));

   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);

   mir_comment(g->mu, "End for loop");
}

static void vlog_lower_jump(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   for (gen_stack_t *it = gs; it != NULL; it = it->up) {
      if (it->loop == NULL)
         continue;
      else if (vlog_kind(v) == V_CONTINUE)
         mir_build_jump(g->mu, it->loop->next_bb);
      else {
         if (mir_is_null(it->loop->exit_bb))
            it->loop->exit_bb = mir_add_block(g->mu);

         mir_build_jump(g->mu, it->loop->exit_bb);
      }
      return;
   }

   if (!vlog_leave_fork(g, v, NULL))
      should_not_reach_here();
}

static void vlog_lower_assert(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   switch (vlog_subkind(v)) {
   case V_ASSERT_UNIQUE:
   case V_ASSERT_PRIORITY:
      if (!opt_get_int(OPT_NO_UNIQUE))
         vlog_lower_unique_fail(g, v, UNIQUE_NO_MATCH);
      return;
   case V_ASSERT_UNIQUE0:
      return;   // See vlog_lower_overlap
   }

   mir_value_t expr = vlog_lower_rvalue(g, vlog_value(v));
   mir_value_t test = vlog_lower_test(g, expr);
   mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(v));

   mir_type_t t_severity = mir_int_type(g->mu, 0, 3);
   mir_value_t severity = mir_const(g->mu, t_severity, SEVERITY_ERROR);

   const int nconds = vlog_conds(v);
   assert(nconds <= 2);

   if (nconds == 0)
      mir_build_assert(g->mu, test, MIR_NULL_VALUE, MIR_NULL_VALUE, severity,
                       locus, MIR_NULL_VALUE, MIR_NULL_VALUE);
   else {
      mir_block_t then_bb = mir_add_block(g->mu);
      mir_block_t else_bb = mir_add_block(g->mu);
      mir_block_t exit_bb = mir_add_block(g->mu);

      mir_build_cond(g->mu, test, then_bb, else_bb);

      mir_set_cursor(g->mu, then_bb, MIR_APPEND);

      vlog_lower_stmts(g, vlog_cond(v, 0), gs);

      if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
         mir_build_jump(g->mu, exit_bb);

      mir_set_cursor(g->mu, else_bb, MIR_APPEND);

      if (nconds == 2)
         vlog_lower_stmts(g, vlog_cond(v, 1), gs);
      else
         mir_build_assert(g->mu, test, MIR_NULL_VALUE, MIR_NULL_VALUE,
                          severity, locus, MIR_NULL_VALUE, MIR_NULL_VALUE);

      if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
         mir_build_jump(g->mu, exit_bb);

      mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
   }
}

////////////////////////////////////////////////////////////////////////////////
// Concurrent assertions

#define SVA_MAX_BOUND (INT32_MAX / 2)

static bool vlog_property_bounds(vlog_node_t v, int64_t *min, int64_t *max)
{
   // Returns false if the bounds of a delay or repetition cannot be used

   *min = *max = 0;

   if (!vlog_has_left(v))
      return true;
   else if (!vlog_get_const(vlog_left(v), min))
      return false;
   else if (!vlog_has_value(v))
      *max = *min;
   else if (vlog_kind(vlog_value(v)) == V_EMPTY)
      *max = SVA_UNBOUNDED;
   else if (!vlog_get_const(vlog_value(v), max) || *max < *min)
      return false;

   return *min >= 0 && *min <= SVA_MAX_BOUND && *max <= SVA_MAX_BOUND;
}

static void vlog_check_bounds_cb(vlog_node_t v, void *context)
{
   vlog_node_t *bad = context;

   int64_t min, max;
   if (!vlog_property_bounds(v, &min, &max))
      *bad = v;
}

static void vlog_sva_op(vlog_gen_t *g, sva_op_t op, mir_value_t check,
                        int64_t arg0, int64_t arg1)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   vlog_string_op(g, op, t_offset, 3, check, mir_const(g->mu, t_offset, arg0),
                  mir_const(g->mu, t_offset, arg1));
}

static mir_value_t vlog_sva_test(vlog_gen_t *g, sva_op_t op, mir_value_t check)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t result = vlog_string_op(g, op, t_offset, 1, check);
   return mir_build_cmp(g->mu, MIR_CMP_NEQ, result,
                        mir_const(g->mu, t_offset, 0));
}

static mir_value_t vlog_lower_sampled(vlog_gen_t *g, vlog_node_t v)
{
   // Use the values of the signals before the current time step

   assert(!g->sampled);

   g->sampled = true;
   mir_value_t value = vlog_lower_rvalue(g, v);
   g->sampled = false;

   return value;
}

static void vlog_find_checks_cb(vlog_node_t v, void *context)
{
   find_checks_t *fc = context;

   switch (vlog_kind(v)) {
   case V_SAMPLE:
      APUSH(fc->samples, v);
      break;
   case V_CHECK:
      APUSH(fc->checks, v);
      break;
   case V_PROPERTY:
      if (vlog_subkind(v) == V_PROP_BOOL)
         APUSH(fc->exprs, vlog_value(v));
      break;
   default:
      break;
   }
}

static void vlog_check_disable_cb(vlog_node_t v, void *context)
{
   // The condition is only evaluated when one of its signals changes

   if (vlog_kind(v) == V_HIER_REF && vlog_has_ref(v)) {
      switch (vlog_kind(vlog_ref(v))) {
      case V_PORT_DECL:
      case V_NET_DECL:
      case V_VAR_DECL:
      case V_LOCAL_DECL:
         if (vlog_kind(vlog_ref(v)) == V_LOCAL_DECL
             || !vlog_has_samples(vlog_ref(v)))
            fatal_at(vlog_loc(v), "sorry, this name cannot be used in a "
                     "disable condition");
         break;
      default:
         break;
      }
   }
}

static void vlog_find_sampled_cb(vlog_node_t v, void *context)
{
   find_checks_t *fc = context;

   switch (vlog_kind(v)) {
   case V_REF:
   case V_HIER_REF:
      break;
   default:
      return;
   }

   if (!vlog_has_ref(v))
      return;

   vlog_node_t d = vlog_ref(v);
   switch (vlog_kind(d)) {
   case V_PORT_DECL:
   case V_NET_DECL:
   case V_VAR_DECL:
      break;
   case V_LOCAL_DECL:
      if (vlog_kind(v) == V_HIER_REF)
         fc->bad = v;
      return;
   default:
      return;
   }

   // The type of an object with a hierarchical name was not known when the
   // assertion was parsed
   if (vlog_kind(v) == V_HIER_REF && !vlog_has_samples(d)) {
      fc->bad = v;
      return;
   }

   // The same declaration may be in several instances
   if (vlog_kind(v) == V_REF) {
      if (hset_contains(fc->seen, d))
         return;

      hset_insert(fc->seen, d);
   }

   vlog_gen_t *g = fc->g;
   vlog_select_t select = vlog_lower_select(g, v);
   if (!mir_is_signal(g->mu, select.obj)) {
      fc->bad = v;
      return;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   vlog_string_op(g, SVA_WATCH, t_offset, 2, select.obj,
                  mir_const(g->mu, t_offset, vlog_is_net(v)));
}

static void vlog_lower_sample_vars(vlog_gen_t *g, vlog_node_t v)
{
   // Storage for the previous values of an expression

   sample_info_t info = {
      .node = v,
      .last = MIR_NULL_VALUE,
      .ring = MIR_NULL_VALUE,
      .pos  = MIR_NULL_VALUE,
   };

   vlog_node_t d = vlog_ref(vlog_target(v));
   const type_info_t *ti = vlog_decl_info(g, d);
   vlog_lower_static_local(g, d, ti, 1);

   int64_t depth = 0;
   vlog_node_t nticks = vlog_param(v, 0);
   if (vlog_kind(nticks) != V_EMPTY
       && (!vlog_get_const(nticks, &depth) || depth < 1 || depth > INT16_MAX))
      fatal_at(vlog_loc(nticks), "the number of clock ticks must be a "
               "constant between 1 and %d", INT16_MAX);

   info.depth = depth;

   mir_type_t t_offset = mir_offset_type(g->mu);

   if (vlog_params(v) > 2) {
      info.last = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP,
                              ident_uniq("last_tick"), 0);
      mir_build_store(g->mu, info.last, mir_const(g->mu, t_offset, -1));
   }

   // Before the first tick this is the value of the expression with the
   // default sampled values, see 1800-2023 section 16.9.3
   g->sampled = true;
   mir_value_t init = vlog_lower_as_object(g, vlog_value(v), ti);
   g->sampled = false;

   if (depth == 0)   // Also used by the functions for the last value
      mir_build_store(g->mu, vlog_get_local(g, d), init);
   else {
      mir_type_t type = ti->type;
      if (depth > 1)
         type = mir_carray_type(g->mu, depth, ti->type);

      info.ring = mir_add_var(g->mu, type, ti->stamp, ident_uniq("past"), 0);

      if (depth == 1)
         mir_build_store(g->mu, info.ring, init);
      else {
         vlog_loop_t loop;
         mir_value_t i = vlog_loop_start(g, &loop, 0);
         mir_build_store(g->mu, mir_build_array_ref(g->mu, info.ring, i), init);
         vlog_loop_end(g, &loop, depth);

         info.pos = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP,
                                ident_uniq("pos"), 0);
         mir_build_store(g->mu, info.pos, mir_const(g->mu, t_offset, 0));
      }
   }

   APUSH(g->samples, info);
}

static void vlog_lower_sva_node(vlog_gen_t *g, mir_value_t check, vlog_node_t v,
                                unsigned *nexprs)
{
   static const sva_node_t map[] = {
      [V_PROP_BOOL]        = SVA_BOOL,
      [V_PROP_DELAY]       = SVA_DELAY,
      [V_PROP_START_DELAY] = SVA_START_DELAY,
      [V_PROP_REPEAT]      = SVA_REPEAT,
      [V_PROP_SEQ_AND]     = SVA_SEQ_AND,
      [V_PROP_SEQ_OR]      = SVA_SEQ_OR,
      [V_PROP_SEQUENCE]    = SVA_SEQUENCE,
      [V_PROP_NOT]         = SVA_NOT,
      [V_PROP_AND]         = SVA_AND,
      [V_PROP_OR]          = SVA_OR,
      [V_PROP_OVERLAP]     = SVA_OVERLAP,
      [V_PROP_NEXT]        = SVA_NEXT_TICK,
   };

   const int nparams = vlog_params(v);
   for (int i = 0; i < nparams; i++)
      vlog_lower_sva_node(g, check, vlog_param(v, i), nexprs);

   const vlog_property_kind_t kind = vlog_subkind(v);
   assert(kind < ARRAY_LEN(map));

   int64_t min, max;
   if (kind == V_PROP_BOOL)
      min = (*nexprs)++, max = 0;
   else if (!vlog_property_bounds(v, &min, &max))
      should_not_reach_here();

   vlog_sva_op(g, SVA_RANGE, check, min, max);
   vlog_sva_op(g, SVA_PUSH, check, map[kind], 0);
}

static void vlog_lower_new_check(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t bad = NULL;
   vlog_visit_only(vlog_value(v), vlog_check_bounds_cb, &bad, V_PROPERTY);

   if (bad != NULL) {
      warn_at(vlog_loc(bad), "sorry, the assertion is not checked as the "
              "bounds of a delay or repetition are not valid");
      return;
   }

   sva_kind_t kind = SVA_ASSERT;
   switch (vlog_subkind(v)) {
   case V_CHECK_ASSUME: kind = SVA_ASSUME; break;
   case V_CHECK_COVER:  kind = SVA_COVER; break;
   }

   unsigned flags = kind;
   const int nconds = vlog_conds(v);
   if (nconds > 0 && vlog_stmts(vlog_cond(v, 0)) > 0)
      flags |= SVA_HAS_PASS;
   if (nconds > 1)
      flags |= SVA_HAS_FAIL;

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_uint8 = mir_int_type(g->mu, 0, UINT8_MAX);
   mir_type_t t_pointer = mir_pointer_type(g->mu, t_uint8);

   mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(v));
   mir_value_t check =
      vlog_string_op(g, SVA_NEW, t_pointer, 2, locus,
                     mir_const(g->mu, t_offset, flags));

   unsigned nexprs = 0;
   vlog_lower_sva_node(g, check, vlog_value(v), &nexprs);

   vlog_sva_op(g, SVA_FINISH, check, 0, 0);

   mir_value_t var = mir_add_var(g->mu, t_pointer, MIR_NULL_STAMP,
                                 vlog_ident(v), 0);
   mir_build_store(g->mu, var, check);

   mir_put_object(g->mu, v, var);
}

static void vlog_lower_new_checks(vlog_gen_t *g, vlog_node_t v)
{
   // Called for a process when it is reset

   find_checks_t fc = { .g = g };
   vlog_visit(v, vlog_find_checks_cb, &fc);

   if (fc.samples.count > 0 || fc.checks.count > 0) {
      fc.seen = hset_new(16);

      for (int i = 0; i < fc.samples.count; i++) {
         vlog_node_t s = fc.samples.items[i];
         hset_insert(fc.seen, vlog_ref(vlog_target(s)));
      }

      for (int i = 0; i < fc.samples.count; i++) {
         vlog_node_t s = fc.samples.items[i];
         vlog_visit(vlog_value(s), vlog_find_sampled_cb, &fc);

         const int nparams = vlog_params(s);
         for (int j = 1; j < nparams; j++)
            vlog_visit(vlog_param(s, j), vlog_find_sampled_cb, &fc);
      }

      for (int i = 0; i < fc.exprs.count; i++)
         vlog_visit(fc.exprs.items[i], vlog_find_sampled_cb, &fc);

      hset_free(fc.seen);

      if (fc.bad != NULL && fc.checks.count == 0)
         fatal_at(vlog_loc(fc.bad), "sorry, this name cannot be used in an "
                  "expression with sampled values");
      else if (fc.bad != NULL) {
         warn_at(vlog_loc(fc.bad), "sorry, the assertion is not checked as "
                 "this name cannot be used in an expression with sampled "
                 "values");
         ARESIZE(fc.checks, 0);
      }

      for (int i = 0; i < fc.samples.count; i++)
         vlog_lower_sample_vars(g, fc.samples.items[i]);

      for (int i = 0; i < fc.checks.count; i++) {
         if (vlog_subkind(fc.checks.items[i]) != V_CHECK_DISABLE)
            vlog_lower_new_check(g, fc.checks.items[i]);
      }
   }

   ACLEAR(fc.samples);
   ACLEAR(fc.checks);
   ACLEAR(fc.exprs);
}

static void vlog_lower_sample(vlog_gen_t *g, vlog_node_t v)
{
   // Move to the next tick of the clock

   const sample_info_t *info = NULL;
   for (int i = 0; i < g->samples.count && info == NULL; i++) {
      if (g->samples.items[i].node == v)
         info = &(g->samples.items[i]);
   }

   assert(info != NULL);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_block_t exit_bb = MIR_NULL_BLOCK;

   if (!mir_is_null(info->last)) {
      // There are also other events that execute the procedure
      vlog_node_t e = vlog_param(v, 2);
      mir_value_t old = vlog_lower_sampled(g, vlog_value(e));
      mir_value_t new = vlog_lower_rvalue(g, vlog_value(e));
      mir_value_t change = vlog_lower_event_test(g, e, old, new);

      mir_value_t now = vlog_string_op(g, SVA_NOW, t_offset, 0);
      mir_value_t last = mir_build_load(g->mu, info->last);
      mir_value_t first = mir_build_cmp(g->mu, MIR_CMP_NEQ, now, last);

      mir_block_t tick_bb = mir_add_block(g->mu);
      exit_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, mir_build_and(g->mu, change, first), tick_bb,
                     exit_bb);

      mir_set_cursor(g->mu, tick_bb, MIR_APPEND);
      mir_build_store(g->mu, info->last, now);
   }

   vlog_node_t d = vlog_ref(vlog_target(v));
   const type_info_t *ti = vlog_decl_info(g, d);
   mir_value_t dst = vlog_get_local(g, d);

   g->sampled = true;
   mir_value_t value = vlog_lower_as_object(g, vlog_value(v), ti);
   g->sampled = false;

   if (info->depth == 0)
      mir_build_store(g->mu, dst, value);
   else {
      mir_value_t ptr = info->ring, pos = MIR_NULL_VALUE;
      if (!mir_is_null(info->pos)) {
         pos = mir_build_load(g->mu, info->pos);
         ptr = mir_build_array_ref(g->mu, info->ring, pos);
      }

      mir_build_store(g->mu, dst, mir_build_load(g->mu, ptr));

      mir_block_t skip_bb = MIR_NULL_BLOCK;
      vlog_node_t gate = vlog_param(v, 1);
      if (vlog_kind(gate) != V_EMPTY) {
         mir_value_t test = vlog_lower_test(g, vlog_lower_sampled(g, gate));

         mir_block_t store_bb = mir_add_block(g->mu);
         skip_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, test, store_bb, skip_bb);

         mir_set_cursor(g->mu, store_bb, MIR_APPEND);
      }

      mir_build_store(g->mu, ptr, value);

      if (!mir_is_null(pos)) {
         mir_value_t zero = mir_const(g->mu, t_offset, 0);
         mir_value_t one = mir_const(g->mu, t_offset, 1);
         mir_value_t next = mir_build_add(g->mu, t_offset, pos, one);
         mir_value_t wrap =
            mir_build_cmp(g->mu, MIR_CMP_EQ, next,
                          mir_const(g->mu, t_offset, info->depth));
         mir_build_store(g->mu, info->pos,
                         mir_build_select(g->mu, t_offset, wrap, zero, next));
      }

      if (!mir_is_null(skip_bb)) {
         mir_build_jump(g->mu, skip_bb);
         mir_set_cursor(g->mu, skip_bb, MIR_APPEND);
      }
   }

   if (!mir_is_null(exit_bb)) {
      mir_build_jump(g->mu, exit_bb);
      mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
   }
}

static void vlog_property_exprs(vlog_node_t v, find_checks_t *fc)
{
   if (vlog_subkind(v) == V_PROP_BOOL)
      APUSH(fc->exprs, vlog_value(v));
   else {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++)
         vlog_property_exprs(vlog_param(v, i), fc);
   }
}

static void vlog_lower_atoms(vlog_gen_t *g, mir_value_t var, vlog_node_t v)
{
   // Evaluate the expressions in the same order as vlog_lower_sva_node

   find_checks_t fc = { .g = g };
   vlog_property_exprs(v, &fc);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_offset, 0);

   for (int i = 0; i < fc.exprs.count; i += SVA_WORD_BITS) {
      mir_value_t bits = zero;
      for (int j = i; j < MIN(i + SVA_WORD_BITS, fc.exprs.count); j++) {
         mir_value_t value = vlog_lower_sampled(g, fc.exprs.items[j]);
         mir_value_t test = vlog_lower_test(g, value);
         mir_value_t bit = mir_const(g->mu, t_offset, INT64_C(1) << (j - i));
         mir_value_t select =
            mir_build_select(g->mu, t_offset, test, bit, zero);
         bits = mir_build_add(g->mu, t_offset, bits, select);
      }

      vlog_string_op(g, SVA_VALUES, t_offset, 3, mir_build_load(g->mu, var),
                     mir_const(g->mu, t_offset, i / SVA_WORD_BITS), bits);
   }

   ACLEAR(fc.exprs);
}

static void vlog_lower_check(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   mir_type_t t_offset = mir_offset_type(g->mu);

   if (vlog_subkind(v) == V_CHECK_DISABLE) {
      vlog_visit(vlog_value(v), vlog_check_disable_cb, NULL);

      mir_value_t value = vlog_lower_rvalue(g, vlog_value(v));
      mir_value_t test = vlog_lower_test(g, value);
      mir_value_t arg =
         mir_build_select(g->mu, t_offset, test, mir_const(g->mu, t_offset, 1),
                          mir_const(g->mu, t_offset, 0));
      mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(v));
      vlog_string_op(g, SVA_DISABLE, t_offset, 2, locus, arg);
      return;
   }

   int hops;
   mir_value_t var = mir_search_object(g->mu, v, &hops);
   if (mir_is_null(var))
      return;   // There was a warning

   assert(hops == 0);

   vlog_lower_atoms(g, var, vlog_value(v));

   mir_block_t wait_bb = mir_add_block(g->mu);
   mir_block_t resume_bb = mir_add_block(g->mu);
   mir_block_t exit_bb = mir_add_block(g->mu);

   mir_value_t step = vlog_sva_test(g, SVA_STEP, mir_build_load(g->mu, var));
   mir_build_cond(g->mu, step, wait_bb, exit_bb);

   mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
   mir_build_wait(g->mu, resume_bb);

   mir_set_cursor(g->mu, resume_bb, MIR_APPEND);

   mir_value_t more = vlog_sva_test(g, SVA_WAIT, mir_build_load(g->mu, var));

   const int nconds = vlog_conds(v);
   if (nconds == 0)
      mir_build_jump(g->mu, exit_bb);
   else {
      // Execute the action block once for each attempt which ended
      mir_block_t action_bb = mir_add_block(g->mu);
      mir_block_t loop_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, more, action_bb, exit_bb);

      mir_set_cursor(g->mu, action_bb, MIR_APPEND);
      mir_build_wait(g->mu, loop_bb);

      mir_set_cursor(g->mu, loop_bb, MIR_APPEND);

      mir_value_t next = vlog_string_op(g, SVA_NEXT, t_offset, 1,
                                        mir_build_load(g->mu, var));

      for (int i = 0; i < nconds; i++) {
         mir_value_t code =
            mir_const(g->mu, t_offset, i == 0 ? SVA_PASS : SVA_FAIL);
         mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_EQ, next, code);

         mir_block_t stmt_bb = mir_add_block(g->mu);
         mir_block_t skip_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, cmp, stmt_bb, skip_bb);

         mir_set_cursor(g->mu, stmt_bb, MIR_APPEND);
         vlog_lower_stmts(g, vlog_cond(v, i), gs);

         if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
            mir_build_jump(g->mu, loop_bb);

         mir_set_cursor(g->mu, skip_bb, MIR_APPEND);
      }

      mir_build_jump(g->mu, exit_bb);
   }

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
}

static bool vlog_case_constant(vlog_node_t v, number_t *result)
{
   switch (vlog_kind(v)) {
   case V_NUMBER:
      *result = vlog_number(v);
      return true;
   case V_REF:
      return vlog_has_ref(v) && vlog_case_constant(vlog_ref(v), result);
   case V_ENUM_NAME:
   case V_LOCALPARAM:
      return vlog_has_value(v) && vlog_case_constant(vlog_value(v), result);
   default:
      return false;
   }
}

static bool vlog_disjoint_items(vlog_node_t v)
{
   // True if the expressions of the case items are constants and any two
   // of different items have a bit with different values

   typedef struct {
      number_t number;
      int      item;
   } expr_t;

   uint8_t wild = 0;   // Bit mask of values which match any other
   switch (vlog_subkind(v)) {
   case V_CASE_INSIDE:
   case V_CASE_X: wild = (1 << LOGIC_X) | (1 << LOGIC_Z); break;
   case V_CASE_Z: wild = (1 << LOGIC_Z); break;
   }

   SCOPED_A(expr_t) list = AINIT;

   const int nitems = vlog_stmts(v);
   for (int i = 0; i < nitems; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      const int nparams = vlog_params(item);
      for (int j = 0; j < nparams; j++) {
         expr_t new = { .item = i };
         if (!vlog_case_constant(vlog_param(item, j), &new.number))
            return false;

         const unsigned width = number_width(new.number);
         for (int k = 0; k < list.count; k++) {
            const expr_t *e = &(list.items[k]);
            if (e->item == i)
               continue;

            const unsigned common = MIN(width, number_width(e->number));
            bool differ = false;
            for (unsigned b = 0; b < common && !differ; b++) {
               const vlog_logic_t b0 = number_bit(new.number, b);
               const vlog_logic_t b1 = number_bit(e->number, b);
               differ = b0 != b1 && !(((1 << b0) | (1 << b1)) & wild);
            }

            if (!differ)
               return false;
         }

         APUSH(list, new);
      }
   }

   return true;
}

static void vlog_lower_case_inside(vlog_gen_t *g, vlog_node_t v,
                                   gen_stack_t *gs)
{
   // See 1800-2023 section 12.5.4

   vlog_node_t value = vlog_value(v);
   mir_value_t shared = vlog_lower_inside_shared(g, value);

   mir_block_t exit_bb = mir_add_block(g->mu);

   vlog_node_t default_item = NULL;
   const int nitems = vlog_stmts(v);
   for (int i = 0; i < nitems; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      if (vlog_params(item) == 0)
         default_item = item;
   }

   vlog_node_t check = vlog_overlap_check(g, default_item);
   mir_value_t *tests LOCAL = NULL, *later LOCAL = NULL;
   if (check != NULL && !vlog_disjoint_items(v)) {
      tests = xcalloc_array(nitems, sizeof(mir_value_t));
      for (int i = 0; i < nitems; i++) {
         vlog_node_t item = vlog_stmt(v, i);
         if (item == default_item)
            tests[i] = MIR_NULL_VALUE;
         else
            tests[i] =
               vlog_lower_test(g, vlog_lower_inside(g, value, shared, item));
      }

      later = vlog_lower_later_tests(g, tests, nitems);
   }

   for (int i = 0; i < nitems; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      if (item == default_item)
         continue;

      mir_value_t test;
      if (tests != NULL)
         test = tests[i];
      else
         test = vlog_lower_test(g, vlog_lower_inside(g, value, shared, item));

      mir_block_t item_bb = mir_add_block(g->mu);
      mir_block_t else_bb = mir_add_block(g->mu);
      mir_build_cond(g->mu, test, item_bb, else_bb);

      mir_set_cursor(g->mu, item_bb, MIR_APPEND);

      if (later != NULL)
         vlog_lower_overlap(g, check, later[i]);

      vlog_lower_stmts(g, item, gs);

      if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
         mir_build_jump(g->mu, exit_bb);

      mir_set_cursor(g->mu, else_bb, MIR_APPEND);
   }

   if (default_item != NULL)
      vlog_lower_stmts(g, default_item, gs);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, exit_bb);

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
}

static mir_value_t vlog_lower_case_expr(vlog_gen_t *g, vlog_node_t v,
                                        mir_type_t context, bool is_string)
{
   if (!is_string)
      return vlog_lower_with_context(g, v, context);

   // Compare the numbers of the entries in the table
   mir_type_t type = mir_vec4_type(g->mu, 32, false);
   return mir_build_cast(g->mu, type, vlog_lower_string(g, v));
}

static mir_value_t vlog_lower_case_test(vlog_gen_t *g,
                                        const mir_value_t *exprs, int nparams,
                                        mir_vec_op_t op, mir_value_t value)
{
   mir_type_t type = mir_get_type(g->mu, value);
   const bool is_real = mir_is(g->mu, value, MIR_TYPE_REAL);
   const bool is_signed = !is_real && mir_get_signed(g->mu, type);

   mir_value_t comb = MIR_NULL_VALUE;
   for (int j = 0; j < nparams; j++) {
      mir_value_t expr = exprs[j];
      mir_type_t expr_type = mir_get_type(g->mu, expr);
      if (!is_signed && !is_real && mir_is_vector(g->mu, expr)) {
         // No sign extension here
         const int size = mir_get_size(g->mu, expr_type);
         mir_type_t us_type = mir_vec4_type(g->mu, size, false);
         expr = mir_build_cast(g->mu, us_type, expr);
      }

      mir_value_t cast = vlog_lower_cast(g, type, expr);

      mir_value_t test;
      if (mir_is_vector(g->mu, cast)) {
         mir_value_t eq = mir_build_binary(g->mu, op, type, cast, value);
         test = mir_build_test(g->mu, eq);
      }
      else
         test = mir_build_cmp(g->mu, MIR_CMP_EQ, cast, value);

      if (mir_is_null(comb))
         comb = test;
      else
         comb = mir_build_or(g->mu, comb, test);
   }

   return comb;
}

static void vlog_lower_case(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   if (vlog_subkind(v) == V_CASE_INSIDE) {
      vlog_lower_case_inside(g, v, gs);
      return;
   }

   mir_comment(g->mu, "Begin case statement");

   const int nitems = vlog_stmts(v);
   mir_block_t *blocks LOCAL = xmalloc_array(nitems, sizeof(mir_block_t));

   mir_vec_op_t op;
   switch (vlog_subkind(v)) {
   case V_CASE_NORMAL: op = MIR_VEC_CASE_EQ; break;
   case V_CASE_X:      op = MIR_VEC_CASEX_EQ; break;
   case V_CASE_Z:      op = MIR_VEC_CASEZ_EQ; break;
   default:            should_not_reach_here();
   }

   // See 1800-2023 section 12.5 for type rules

   int nexprs = 0, default_item = -1;
   unsigned max_width = vlog_width(vlog_value(v));
   bool all_signed = vlog_is_signed(vlog_value(v));
   bool is_real = vlog_is_real(vlog_value(v));
   bool is_string = vlog_is_string(vlog_value(v));
   for (int i = 0; i < nitems; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      assert(vlog_kind(item) == V_CASE_ITEM);

      const int nparams = vlog_params(item);
      if (nparams == 0)
         default_item = i;

      for (int j = 0; j < nparams; j++) {
         vlog_node_t p = vlog_param(item, j);
         max_width = MAX(max_width, vlog_width(p));
         all_signed &= vlog_is_signed(p);
         is_real |= vlog_is_real(p);
         is_string |= vlog_is_string(p);
      }

      nexprs += nparams;
   }

   vlog_node_t check =
      default_item == -1 ? NULL
      : vlog_overlap_check(g, vlog_stmt(v, default_item));

   // The expressions after the first which matches are not evaluated
   bool in_order = false;
   for (int i = 0; i < nitems && check == NULL && !in_order; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      const int nparams = vlog_params(item);
      for (int j = 0; j < nparams && !in_order; j++)
         in_order = vlog_has_side_effects(vlog_param(item, j));
   }

   mir_value_t *exprs LOCAL = xmalloc_array(nexprs, sizeof(mir_value_t));

   mir_type_t context = MIR_NULL_TYPE;
   if (max_width > 0 && !is_real)
      context = mir_vec4_type(g->mu, max_width, all_signed);

   mir_value_t value = vlog_lower_case_expr(g, vlog_value(v), context,
                                            is_string);
   mir_type_t value_type = mir_get_type(g->mu, value);

   bool is_signed = is_real ? false : mir_get_signed(g->mu, value_type);
   int width = is_real ? 0 : mir_get_size(g->mu, value_type);

   for (int i = 0, nexpr = 0; i < nitems; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      assert(vlog_kind(item) == V_CASE_ITEM);

      blocks[i] = mir_add_block(g->mu);

      const int nparams = in_order ? 0 : vlog_params(item);
      for (int j = 0; j < nparams; j++) {
         mir_value_t expr =
            vlog_lower_case_expr(g, vlog_param(item, j), context, is_string);
         exprs[nexpr++] = expr;

         if (!mir_is(g->mu, expr, MIR_TYPE_REAL)) {
            mir_type_t expr_type = mir_get_type(g->mu, expr);
            is_signed &= mir_get_signed(g->mu, expr_type);
            width = MAX(width, mir_get_size(g->mu, expr_type));
         }
      }
   }

   mir_type_t type;
   if (is_real)
      type = mir_real_type(g->mu, -DBL_MAX, DBL_MAX);
   else
      type = mir_vec4_type(g->mu, width,
                           is_signed && (all_signed || !in_order));

   if (!is_real && !mir_get_signed(g->mu, type)
       && mir_get_signed(g->mu, value_type)) {
      // No sign extension here
      const int size = mir_get_size(g->mu, value_type);
      mir_type_t us_type = mir_vec4_type(g->mu, size, false);
      value = mir_build_cast(g->mu, us_type, value);
   }

   value = vlog_lower_cast(g, type, value);

   mir_value_t *tests LOCAL = NULL, *later LOCAL = NULL;
   if (check != NULL && !vlog_disjoint_items(v)) {
      tests = xcalloc_array(nitems, sizeof(mir_value_t));
      for (int i = 0, nexpr = 0; i < nitems; i++) {
         vlog_node_t item = vlog_stmt(v, i);
         tests[i] = vlog_lower_case_test(g, exprs + nexpr, vlog_params(item),
                                         op, value);
         nexpr += vlog_params(item);
      }

      later = vlog_lower_later_tests(g, tests, nitems);
   }

   for (int i = 0, nexpr = 0; i < nitems; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      assert(vlog_kind(item) == V_CASE_ITEM);

      if (i == default_item)
         continue;

      if (in_order) {
         const int nparams = vlog_params(item);
         for (int j = 0; j < nparams; j++) {
            mir_value_t expr =
               vlog_lower_case_expr(g, vlog_param(item, j), context, is_string);
            mir_value_t test =
               vlog_lower_case_test(g, &expr, 1, op, value);

            mir_block_t next_bb = mir_add_block(g->mu);
            mir_build_cond(g->mu, test, blocks[i], next_bb);
            mir_set_cursor(g->mu, next_bb, MIR_APPEND);
         }

         continue;
      }

      mir_block_t else_bb = mir_add_block(g->mu);

      mir_value_t comb;
      if (tests != NULL)
         comb = tests[i];
      else
         comb = vlog_lower_case_test(g, exprs + nexpr, vlog_params(item),
                                         op, value);

      nexpr += vlog_params(item);

      if (mir_is_null(comb))
         mir_build_jump(g->mu, blocks[i]);
      else
         mir_build_cond(g->mu, comb, blocks[i], else_bb);

      mir_set_cursor(g->mu, else_bb, MIR_APPEND);
   }

   mir_block_t exit_bb;
   if (default_item == -1)
      exit_bb = mir_get_cursor(g->mu, NULL);
   else {
      mir_build_jump(g->mu, blocks[default_item]);
      exit_bb = mir_add_block(g->mu);
   }

   for (int i = 0; i < nitems; i++) {
      vlog_node_t item = vlog_stmt(v, i);
      assert(vlog_kind(item) == V_CASE_ITEM);

      mir_set_cursor(g->mu, blocks[i], MIR_APPEND);

      if (later != NULL && i != default_item)
         vlog_lower_overlap(g, check, later[i]);

      vlog_lower_stmts(g, item, gs);

      if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
         mir_build_jump(g->mu, exit_bb);
   }

   mir_set_cursor(g->mu, exit_bb, MIR_APPEND);

   mir_comment(g->mu, "End case statement");
}

static void vlog_lower_return(vlog_gen_t *g, vlog_node_t v)
{
   if (g->fork != NULL) {
      if (!vlog_leave_fork(g, v, NULL))
         should_not_reach_here();
      return;
   }

   mir_value_t result = MIR_NULL_VALUE;
   if (vlog_has_value(v)) {
      const type_info_t *ti = vlog_decl_info(g, vlog_ref(v));
      vlog_check_array_size(vlog_ref(v), vlog_value(v));
      result = vlog_lower_as_decl(g, vlog_ref(v), vlog_value(v), ti);
   }

   if (mir_is_null(g->exit))
      mir_build_return(g->mu, result);
   else {
      if (!mir_is_null(result)) {
         mir_value_t var = vlog_get_local(g, vlog_ref(v));
         mir_build_store(g->mu, var, result);
      }

      mir_build_jump(g->mu, g->exit);
   }
}

static void vlog_lower_dpi_call(vlog_gen_t *g, vlog_node_t v)
{
   // Call a function implemented in C with pointers to the variables which
   // have the arguments and the result

   vlog_node_t decl = vlog_ref(v);
   const bool has_result =
      vlog_kind(decl) == V_FUNC_DECL && vlog_has_type(decl);
   const int nports = vlog_ports(decl);

   mir_value_t *args LOCAL = xmalloc_array(nports + 2, sizeof(mir_value_t));

   if (nports > DPI_MAX_ARGS)
      fatal_at(vlog_loc(decl), "sorry, imported functions with more than %d "
               "arguments are not supported", DPI_MAX_ARGS);

   int nargs = 0;
   args[nargs++] = vlog_lower_systf_context(g);

   for (int i = 0; i < nports; i++)
      args[nargs++] = vlog_get_local(g, vlog_port(decl, i));

   if (has_result)
      args[nargs++] = vlog_get_local(g, decl);

   mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(v));
   mir_build_syscall(g->mu, vlog_ident(v), MIR_NULL_TYPE, MIR_NULL_STAMP,
                     locus, args, nargs);
}

static void vlog_lower_task_args(vlog_gen_t *g, vlog_node_t v,
                                 const ref_arg_t *refs)
{
   vlog_node_t decl = vlog_ref(v);
   ident_t func = ident_prefix(vlog_ident2(decl), vlog_ident(decl), '.');

   const bool is_method = vlog_flags(decl) & VLOG_F_METHOD;
   const bool package = !is_method && (vlog_flags(decl) & VLOG_F_PACKAGE);
   const bool is_virtual = vlog_is_interface_call(v);

   if (is_virtual)
      ;
   else if (package) {
      // Generate a copy of the task in each instance which calls it
      ident_t parent = mir_get_parent(g->mu);
      func = ident_sprintf("%s.%s", istr(parent), istr(func));

      if (refs != NULL)
         func = vlog_ref_variant(g, decl, func, refs);

      mir_defer(mir_get_context(g->mu), func, parent, MIR_UNIT_PROCEDURE,
                vlog_lower_task_decl, vlog_to_object(decl));
   }
   else if (refs != NULL) {
      ident_t variant = vlog_ref_variant(g, decl, func, refs);
      if (variant != func) {
         func = variant;
         mir_defer(mir_get_context(g->mu), func, vlog_scope_name(decl),
                   MIR_UNIT_PROCEDURE, vlog_lower_task_decl,
                   vlog_to_object(decl));
      }
   }

   const int nparams = vlog_params(v);
   mir_value_t *args LOCAL =
      xmalloc_array(nparams + 1, sizeof(mir_value_t));

   SCOPED_A(mir_value_t) temps = AINIT;

   const int nsaved = g->saved.count;

   mir_value_t code = MIR_NULL_VALUE;
   if (is_virtual)
      code = vlog_lower_interface_call(g, v, &(args[0]));
   else
      args[0] = vlog_context_for_call(g, v);

   for (int i = 0; i < nparams; i++) {
      vlog_node_t port = vlog_port(decl, i);
      const type_info_t *ti = vlog_decl_info(g, port);

      vlog_check_virtual_value(port, vlog_param(v, i));

      if (refs != NULL && refs[i].by_ref)
         args[i + 1] = refs[i].value;
      else if (vlog_subkind(port) != V_PORT_INPUT) {
         args[i + 1] = vlog_lower_output_arg(g, port, vlog_param(v, i));
         APUSH(temps, args[i + 1]);
      }
      else
         args[i + 1] = vlog_lower_as_decl(g, port, vlog_param(v, i), ti);

      if (i == 0 && is_method) {
         const saved_value_t this = { port, args[1] };
         APUSH(g->saved, this);
      }
   }

   ATRIM(g->saved, nsaved);

   if (vlog_dpi_call(decl) != NULL)
      vlog_lower_dpi_args(g, v, args + 1);

   vlog_pin_arrays(g, refs, nparams, 1);

   if (is_method)
      vlog_check_method_object(g, v, args[1]);

   if (is_virtual || (is_method && vlog_is_virtual_call(v))) {
      mir_value_t var = is_virtual ? code : vlog_lower_virtual(g, v, args);
      mir_block_t resume_bb = mir_add_block(g->mu);
      mir_build_indirect_pcall(g->mu, var, resume_bb, args, nparams + 1);

      mir_set_cursor(g->mu, resume_bb, MIR_APPEND);
      mir_build_indirect_resume(g->mu, var);
   }
   else {
      mir_block_t resume_bb = mir_add_block(g->mu);
      mir_build_pcall(g->mu, func, resume_bb, args, nparams + 1);

      mir_set_cursor(g->mu, resume_bb, MIR_APPEND);
      mir_build_resume(g->mu, func);
   }

   vlog_pin_arrays(g, refs, nparams, -1);

   if (temps.count > 0) {
      for (int i = 0, pos = 0; i < nparams; i++) {
         vlog_node_t port = vlog_port(decl, i);
         if (vlog_subkind(port) != V_PORT_INPUT
             && (refs == NULL || !refs[i].by_ref)) {
            mir_value_t tmp = AGET(temps, pos++);
            if (vlog_subkind(port) == V_PORT_CONST_REF)
               continue;

            mir_value_t value = mir_build_load(g->mu, tmp);
            vlog_copy_out(g, port, vlog_param(v, i), value);
         }
      }

      ACLEAR(temps);
   }
}

static void vlog_lower_user_tcall(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t decl = vlog_ref(v);
   if (!vlog_has_ref_ports(decl)) {
      vlog_lower_task_args(g, v, NULL);
      return;
   }

   const int nports = vlog_ports(decl);
   ref_arg_t *refs LOCAL = xcalloc_array(nports, sizeof(ref_arg_t));
   mir_value_t in_range = vlog_lower_ref_args(g, v, refs);

   if (vlog_is_virtual_call(v)) {
      // Other processes run before the task ends so the argument cannot be
      // copied
      for (int i = 0; i < nports; i++) {
         if (refs[i].by_ref && mir_is_signal(g->mu, refs[i].value))
            fatal_at(vlog_loc(vlog_param(v, i)), "sorry, a variable of a "
                     "module cannot be passed by reference to virtual task "
                     "%pQ, use a member of an object or a local variable",
                     vlog_ident(decl));
      }
   }

   int64_t range_const;
   if (mir_get_const(g->mu, in_range, &range_const)) {
      if (!range_const)
         memset(refs, '\0', nports * sizeof(ref_arg_t));

      vlog_lower_task_args(g, v, refs);
      return;
   }

   mir_block_t ref_bb = mir_add_block(g->mu);
   mir_block_t copy_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, in_range, ref_bb, copy_bb);

   mir_set_cursor(g->mu, ref_bb, MIR_APPEND);
   vlog_lower_task_args(g, v, refs);
   mir_build_jump(g->mu, merge_bb);

   // An element outside the array has the default value and assignments to
   // it have no effect
   mir_set_cursor(g->mu, copy_bb, MIR_APPEND);
   memset(refs, '\0', nports * sizeof(ref_arg_t));
   vlog_lower_task_args(g, v, refs);
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
}

static void vlog_find_forks_cb(vlog_node_t v, void *context)
{
   node_list_t *list = context;
   APUSH(*list, v);
}

static mir_value_t vlog_lower_fork_control(vlog_gen_t *g, fork_op_t op,
                                           mir_value_t arg0, int arg1)
{
   mir_type_t t_offset = mir_offset_type(g->mu);
   if (mir_is_null(arg0))
      arg0 = mir_const(g->mu, t_offset, 0);

   mir_value_t result =
      mir_build_fork_control(g->mu, mir_enum(op), arg0,
                             mir_const(g->mu, t_offset, arg1));
   mir_build_consume(g->mu, result);
   return result;
}

static mir_value_t vlog_lower_fork_mark(vlog_gen_t *g, vlog_node_t v)
{
   // Disabling a block also terminates the processes started inside it

   SCOPED_A(vlog_node_t) forks = AINIT;
   vlog_visit_only(v, vlog_find_forks_cb, &forks, V_FORK);

   bool found = false;
   for (int i = 0; i < forks.count; i++)
      found |= vlog_subkind(forks.items[i]) != V_JOIN_ALL;

   if (!found)
      return MIR_NULL_VALUE;

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t var = mir_add_var(g->mu, t_offset, MIR_NULL_STAMP,
                                 ident_uniq("mark"), 0);
   mir_value_t mark =
      vlog_lower_fork_control(g, FORK_MARK, MIR_NULL_VALUE, 0);
   mir_build_store(g->mu, var, mark);
   return var;
}

static void vlog_lower_leave_block(vlog_gen_t *g, const block_info_t *block,
                                   bool outermost)
{
   // The reports of deferred assertions are only cancelled if the block is
   // the outermost scope of the process, see 1800-2023 section 16.4.2

   if (!mir_is_null(block->mark))
      vlog_lower_fork_control(g, FORK_DISABLE,
                              mir_build_load(g->mu, block->mark), outermost);

   mir_build_jump(g->mu, block->exit_bb);
}

static void vlog_lower_terminate(vlog_gen_t *g, fork_op_t op, mir_value_t arg)
{
   // The active process may be one of those that are terminated

   mir_value_t killed = vlog_lower_fork_control(g, op, arg, 0);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t test = mir_build_cmp(g->mu, MIR_CMP_NEQ, killed,
                                    mir_const(g->mu, t_offset, 0));

   mir_block_t wait_bb = mir_add_block(g->mu);
   mir_block_t next_bb = mir_add_block(g->mu);

   mir_build_cond(g->mu, test, wait_bb, next_bb);

   mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
   mir_build_wait(g->mu, next_bb);   // The process is never resumed

   mir_set_cursor(g->mu, next_bb, MIR_APPEND);
}

static bool vlog_leave_target(vlog_gen_t *g, gen_stack_t *it, vlog_node_t v,
                              ident_t name, block_info_t *target)
{
   // True if this is what a disable, break, continue or return statement
   // leaves

   switch (vlog_kind(v)) {
   case V_BREAK:
      if (it->loop == NULL)
         return false;
      else if (mir_is_null(it->loop->exit_bb))
         it->loop->exit_bb = mir_add_block(g->mu);

      *target = (block_info_t){ .exit_bb = it->loop->exit_bb };
      return true;
   case V_CONTINUE:
      if (it->loop == NULL)
         return false;

      *target = (block_info_t){ .exit_bb = it->loop->next_bb };
      return true;
   case V_RETURN:
      if (it->block == NULL || !it->block->is_task)
         return false;

      *target = *(it->block);
      return true;
   default:
      if (it->block == NULL || it->block->name != name)
         return false;

      *target = *(it->block);
      return true;
   }
}

static bool vlog_leave_fork(vlog_gen_t *g, vlog_node_t v, ident_t name)
{
   // Search the blocks which contain the fork that started this process

   mir_type_t t_offset = mir_offset_type(g->mu);

   int levels = 1;
   for (fork_info_t *f = g->fork; f != NULL; f = f->parent->fork, levels++) {
      mir_value_t nlevels = mir_const(g->mu, t_offset, levels);

      if (name != NULL && vlog_has_ident(f->node)
          && vlog_ident(f->node) == name) {
         vlog_lower_fork_control(g, FORK_LEAVE, nlevels, 0);
         mir_build_return(g->mu, MIR_NULL_VALUE);
         return true;
      }
      else if (vlog_subkind(f->node) != V_JOIN_ALL)
         break;   // The parent process may be doing something else

      for (gen_stack_t *it = f->stack; it != NULL; it = it->up) {
         block_info_t target;
         if (vlog_leave_target(f->parent, it, v, name, &target)) {
            APUSH(f->targets, target);
            vlog_lower_fork_control(g, FORK_LEAVE, nlevels, f->targets.count);
            mir_build_return(g->mu, MIR_NULL_VALUE);
            return true;
         }
      }
   }

   return false;
}

static void vlog_lower_disable(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   if (!vlog_has_ident(v)) {
      // The disable fork statement
      vlog_lower_fork_control(g, FORK_DISABLE, MIR_NULL_VALUE, 0);
      return;
   }

   ident_t name = vlog_ident(v);

   const int64_t number = vlog_ival(v);

   bool outside = number != 0;
   for (gen_stack_t *it = gs; outside && it != NULL; it = it->up)
      outside = it->block == NULL || it->block->number != number;

   if (outside) {
      // The statement is not inside the block or other processes may
      // execute it as well
      if (mir_get_kind(g->mu) == MIR_UNIT_FUNCTION)
         fatal_at(vlog_loc(v), "sorry, cannot disable %pQ from here", name);

      mir_type_t t_offset = mir_offset_type(g->mu);
      vlog_lower_terminate(g, FORK_STOP,
                           mir_const(g->mu, t_offset, number));
      return;
   }

   for (gen_stack_t *it = gs; it != NULL; it = it->up) {
      if (it->block != NULL && it->block->name == name) {
         const bool outermost = it->up != NULL && it->up->up == NULL
            && mir_get_kind(g->mu) == MIR_UNIT_PROCESS;
         vlog_lower_leave_block(g, it->block, outermost);
         return;
      }
   }

   if (vlog_leave_fork(g, v, name))
      return;

   fatal_at(vlog_loc(v), "sorry, cannot disable %pQ from here", name);
}

typedef struct {
   vlog_gen_t  *g;
   node_list_t  decls;
} find_shared_t;

static bool vlog_is_local(vlog_node_t d)
{
   switch (vlog_kind(d)) {
   case V_LOCAL_DECL:
   case V_VAR_DECL:
   case V_TF_PORT_DECL:
   case V_LOCALPARAM:
   case V_FUNC_DECL:
      return true;
   default:
      return false;
   }
}

static void vlog_find_shared_cb(vlog_node_t v, void *context)
{
   find_shared_t *fs = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (vlog_has_ref(v) && vlog_is_local(vlog_ref(v))) {
         vlog_node_t d = vlog_ref(v);

         int hops;
         if (!mir_is_null(mir_search_object(fs->g->mu, d, &hops)))
            break;   // Belongs to the module or an outer process
         else if (vlog_is_package_var(d)
                  || vlog_package_subr(fs->g, d) != NULL)
            break;   // Belongs to a package

         if (vlog_kind(d) == V_FUNC_DECL)
            fatal_at(vlog_loc(v), "sorry, the result of function %pQ cannot "
                     "be used inside a fork", vlog_ident(d));

         hset_insert(fs->g->shared, d);
      }
      break;
   case V_SEQ_BLOCK:
   case V_FORK:
      {
         const int ndecls = vlog_decls(v);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t d = vlog_decl(v, i);
            if (vlog_kind(d) == V_LOCAL_DECL
                && !(vlog_flags(d) & VLOG_F_AUTOMATIC)
                && (!vlog_has_value(d) || vlog_is_static_init(d)))
               APUSH(fs->decls, d);
         }
      }
      break;
   default:
      break;
   }
}

static void vlog_find_shared(vlog_gen_t *g, vlog_node_t v)
{
   // Find the variables of this process or subroutine which are used in
   // the processes started by a fork statement

   SCOPED_A(vlog_node_t) forks = AINIT;
   vlog_visit_only(v, vlog_find_forks_cb, &forks, V_FORK);

   if (forks.count == 0)
      return;

   g->shared = hset_new(16);

   find_shared_t fs = { .g = g };

   for (int i = 0; i < forks.count; i++) {
      const int nstmts = vlog_stmts(forks.items[i]);
      for (int j = 0; j < nstmts; j++)
         vlog_visit(vlog_stmt(forks.items[i], j), vlog_find_shared_cb, &fs);
   }

   if (g->fork == NULL && mir_get_kind(g->mu) == MIR_UNIT_PROCESS) {
      // There is only one copy of the static variables declared inside
      // the fork
      for (int i = 0; i < fs.decls.count; i++) {
         vlog_node_t d = fs.decls.items[i];

         int hops;
         if (!mir_is_null(mir_search_object(g->mu, d, &hops)))
            continue;   // In a nested fork

         hset_insert(g->shared, d);

         const type_info_t *ti = vlog_decl_info(g, d);
         vlog_lower_static_local(g, d, ti, vlog_size(d));
      }
   }

   ACLEAR(fs.decls);
}

static void vlog_find_captures_cb(vlog_node_t v, void *context)
{
   find_shared_t *fs = context;

   if (!vlog_has_ref(v) || !vlog_is_local(vlog_ref(v)))
      return;

   vlog_node_t d = vlog_ref(v);

   int hops;
   if (mir_is_null(mir_search_object(fs->g->mu, d, &hops)) || hops > 0)
      return;

   for (int i = 0; i < fs->decls.count; i++) {
      if (fs->decls.items[i] == d)
         return;
   }

   APUSH(fs->decls, d);
}

static void vlog_lower_fork_process(fork_info_t *info, vlog_node_t s)
{
   // The statements of a fork run in separate processes which are given
   // pointers to the local variables of the parent process

   vlog_gen_t *parent = info->parent;

   ident_t inst = mir_get_parent(parent->mu);
   if (inst == NULL && vlog_subkind(info->node) >= V_JOIN_OBSERVED) {
      // The report of an assertion in a function of a package cannot be
      // deferred
      vlog_lower_stmt(parent, s, info->stack);
      return;
   }
   else if (inst == NULL)
      fatal_at(vlog_loc(info->node), "sorry, a fork cannot be used in a "
               "function which is called by another function of a package");

   find_shared_t fs = { .g = parent };
   vlog_visit_only(s, vlog_find_captures_cb, &fs, V_REF);

   if (fs.decls.count > MAX_CAPTURE)
      fatal_at(vlog_loc(s), "sorry, more than %d local variables used in a "
               "process of a fork are not supported", MAX_CAPTURE);

   ident_t name = ident_sprintf("%s#fork%d",
                                istr(mir_get_name(parent->mu, MIR_NULL_VALUE)),
                                parent->nforks++);

   mir_unit_t *mu = mir_unit_new(parent->mir, name, vlog_to_object(s),
                                 MIR_UNIT_PROCESS,
                                 mir_get_shape(parent->mir, inst));

   vlog_gen_t g = {
      .mu   = mu,
      .mir  = parent->mir,
      .fork = info,
   };

   mir_block_t start_bb = mir_add_block(mu);
   assert(start_bb.id == 1);

   mir_value_t *args LOCAL =
      xmalloc_array(fs.decls.count + 1, sizeof(mir_value_t));
   args[0] = mir_build_context_upref(parent->mu, 1);

   for (int i = 0; i < fs.decls.count; i++) {
      vlog_node_t d = fs.decls.items[i];
      args[i + 1] = vlog_get_local(parent, d);

      const type_info_t *ti = vlog_decl_info(&g, d);
      mir_type_t type = mir_is_signal(parent->mu, args[i + 1])
         ? ti->signal : mir_pointer_type(mu, ti->type);

      mir_value_t param =
         mir_add_param(mu, type, MIR_NULL_STAMP, vlog_ident(d));
      mir_value_t var =
         mir_add_var(mu, type, MIR_NULL_STAMP, vlog_ident(d), 0);
      mir_build_store(mu, var, param);
      mir_put_object(mu, d, var);
   }

   vlog_find_shared(&g, s);

   mir_build_return(mu, MIR_NULL_VALUE);

   mir_set_cursor(mu, start_bb, MIR_APPEND);

   gen_stack_t gs = {};

   vlog_lower_stmt(&g, s, &gs);

   if (!mir_block_finished(mu, MIR_NULL_BLOCK)) {
      vlog_lower_fork_control(&g, FORK_EXIT, MIR_NULL_VALUE, 0);
      mir_build_return(mu, MIR_NULL_VALUE);
   }

   mir_optimise(mu, MIR_PASS_O1);
   mir_put_unit(parent->mir, mu);

   vlog_lower_cleanup(&g);

   mir_type_t t_offset = mir_offset_type(parent->mu);
   mir_value_t closure = mir_build_closure(parent->mu, name, t_offset, args,
                                           fs.decls.count + 1);
   mir_build_fork_process(parent->mu, closure);

   ACLEAR(fs.decls);
}

static void vlog_lower_fork(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   vlog_lower_locals(g, v);

   const int nstmts = vlog_stmts(v);
   if (nstmts == 0)
      return;

   fork_info_t info = {
      .parent = g,
      .node   = v,
      .stack  = gs,
   };

   for (int i = 0; i < nstmts; i++)
      vlog_lower_fork_process(&info, vlog_stmt(v, i));

   if (vlog_ival(v) != 0) {
      mir_type_t t_offset = mir_offset_type(g->mu);
      vlog_lower_fork_control(g, FORK_BLOCK,
                              mir_const(g->mu, t_offset, vlog_ival(v)),
                              nstmts);
   }

   int wait_for = 0;
   switch (vlog_subkind(v)) {
   case V_JOIN_ALL: wait_for = nstmts; break;
   case V_JOIN_ANY: wait_for = 1; break;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t count = mir_const(g->mu, t_offset, nstmts);
   if (vlog_subkind(v) < V_JOIN_OBSERVED)
      vlog_lower_fork_control(g, FORK_JOIN, count, wait_for);
   else if (mir_get_parent(g->mu) != NULL) {
      vlog_lower_fork_control(g, FORK_JOIN, count, 0);
      vlog_lower_fork_control(g, FORK_REPORT, MIR_NULL_VALUE,
                              vlog_subkind(v) == V_JOIN_FINAL);
   }

   if (wait_for > 0) {
      mir_block_t resume_bb = mir_add_block(g->mu);
      mir_build_wait(g->mu, resume_bb);

      mir_set_cursor(g->mu, resume_bb, MIR_APPEND);
   }

   if (info.targets.count > 0) {
      // One of the processes may have disabled an outer block
      mir_value_t status =
         vlog_lower_fork_control(g, FORK_STATUS, MIR_NULL_VALUE, 0);

      for (int i = 0; i < info.targets.count; i++) {
         mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_EQ, status,
                                         mir_const(g->mu, t_offset, i + 1));

         mir_block_t leave_bb = mir_add_block(g->mu);
         mir_block_t next_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, cmp, leave_bb, next_bb);

         mir_set_cursor(g->mu, leave_bb, MIR_APPEND);
         vlog_lower_leave_block(g, &(info.targets.items[i]), false);

         mir_set_cursor(g->mu, next_bb, MIR_APPEND);
      }
   }

   ACLEAR(info.targets);
}

static void vlog_lower_exit(vlog_gen_t *g, vlog_node_t v)
{
   // Terminate the program, see 1800-2023 section 24.7

   if (mir_get_kind(g->mu) == MIR_UNIT_FUNCTION)
      fatal_at(vlog_loc(v), "sorry, $exit cannot be used in a function");

   vlog_lower_terminate(g, FORK_KILL, MIR_NULL_VALUE);
}

static void vlog_lower_wait_object(vlog_gen_t *g, vlog_node_t v,
                                   gen_stack_t *gs)
{
   // Wait for a condition which depends on an object of a class or a local
   // variable

   vlog_node_t ctrl = vlog_value(vlog_stmt(v, 0));

   mir_value_t again_var = MIR_NULL_VALUE;
   if (vlog_waits_by_test(g, vlog_value(v)))
      again_var = vlog_lower_wait_flag(g);

   mir_value_t trigger_var = MIR_NULL_VALUE;
   if (vlog_params(ctrl) > 0)
      trigger_var = vlog_lower_trigger_var(g, ctrl);

   mir_block_t test_bb = mir_add_block(g->mu);
   mir_block_t wait_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);

   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, test_bb, MIR_APPEND);

   mir_value_t test = vlog_lower_test(g, vlog_lower_rvalue(g, vlog_value(v)));
   mir_build_cond(g->mu, test, cont_bb, wait_bb);

   mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
   vlog_lower_wait_again(g, trigger_var, again_var);
   mir_build_jump(g->mu, test_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);

   const int nstmts = vlog_stmts(v);
   for (int i = 1; i < nstmts; i++)
      vlog_lower_stmt(g, vlog_stmt(v, i), gs);
}

static void vlog_lower_wait_fork(vlog_gen_t *g, vlog_node_t v)
{
   assert(!vlog_has_value(v));   // Others are replaced by vlog_simp

   mir_value_t result =
      vlog_lower_fork_control(g, FORK_WAIT, MIR_NULL_VALUE, 0);
   mir_value_t zero = mir_const(g->mu, mir_offset_type(g->mu), 0);
   mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_NEQ, result, zero);

   mir_block_t wait_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, cmp, wait_bb, cont_bb);

   mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
   mir_build_wait(g->mu, cont_bb);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
}

static void vlog_lower_event_trigger(vlog_gen_t *g, vlog_node_t v)
{
   if (vlog_is_event_member(vlog_target(v))) {
      // The value changes and has the time of the event
      vlog_node_t target = vlog_target(v);
      mir_type_t type = mir_vec2_type(g->mu, 64, true);
      mir_value_t old = vlog_lower_as_type(g, target, type);
      mir_value_t new = vlog_string_op(g, OBJECT_STAMP, type, 1, old);
      vlog_assign_variable(g, target, new, NULL);
      return;
   }

   mir_value_t in_range;
   mir_value_t nets = vlog_lower_named_event(g, vlog_target(v), &in_range);

   mir_value_t after;
   if (vlog_has_delay(v))
      after = vlog_lower_time(g, vlog_value(vlog_delay(v)));
   else {
      const bool nonblock = vlog_subkind(v) == V_TRIGGER_NONBLOCKING;
      after = mir_const(g->mu, mir_time_type(g->mu), nonblock ? 0 : -1);
   }

   int64_t cond;
   if (mir_get_const(g->mu, in_range, &cond)) {
      if (cond)
         mir_build_trigger_event(g->mu, nets, after);
      return;
   }

   mir_block_t trigger_bb = mir_add_block(g->mu);
   mir_block_t merge_bb = mir_add_block(g->mu);
   mir_build_cond(g->mu, in_range, trigger_bb, merge_bb);

   mir_set_cursor(g->mu, trigger_bb, MIR_APPEND);
   mir_build_trigger_event(g->mu, nets, after);
   mir_build_jump(g->mu, merge_bb);

   mir_set_cursor(g->mu, merge_bb, MIR_APPEND);
}

static void vlog_lower_seq_block(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   vlog_lower_locals(g, v);

   if (vlog_has_ident(v)) {
      mir_block_t exit_bb = mir_add_block(g->mu);

      block_info_t block = {
         .name    = vlog_ident(v),
         .exit_bb = exit_bb,
         .mark    = vlog_lower_fork_mark(g, v),
         .number  = vlog_ival(v),
      };

      gen_stack_t this = vlog_push_block(gs, &block);

      vlog_lower_stmts(g, v, &this);

      if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
         mir_build_jump(g->mu, exit_bb);

      mir_set_cursor(g->mu, exit_bb, MIR_APPEND);
   }
   else
      vlog_lower_stmts(g, v, gs);
}

static void vlog_lower_stmt(vlog_gen_t *g, vlog_node_t s, gen_stack_t *gs)
{
   mir_set_loc(g->mu, vlog_loc(s));

   switch (vlog_kind(s)) {
   case V_TIMING:
      vlog_lower_timing(g, s, gs);
      break;
   case V_BASSIGN:
      vlog_lower_blocking_assignment(g, s);
      break;
   case V_NBASSIGN:
      vlog_lower_non_blocking_assignment(g, s);
      break;
   case V_FORCE:
   case V_ASSIGN:  // Legacy procedural assign
      vlog_lower_force(g, s);
      break;
   case V_RELEASE:
   case V_DEASSIGN:
      vlog_lower_release(g, s);
      break;
   case V_OP_ASSIGN:
      vlog_lower_operator_assignment(g, s);
      break;
   case V_SEQ_BLOCK:
      vlog_lower_seq_block(g, s, gs);
      break;
   case V_SYS_TCALL:
      if (icmp(vlog_ident(s), "$exit"))
         vlog_lower_exit(g, s);
      else
         vlog_lower_sys_tfcall(g, s);
      break;
   case V_IF:
      vlog_lower_if(g, s, gs);
      break;
   case V_FOREVER:
      vlog_lower_forever(g, s, gs);
      break;
   case V_REPEAT:
      vlog_lower_repeat(g, s, gs);
      break;
   case V_WHILE:
      vlog_lower_while(g, s, gs);
      break;
   case V_DO_WHILE:
      vlog_lower_do_while(g, s, gs);
      break;
   case V_FOR_LOOP:
      vlog_lower_for_loop(g, s, gs);
      break;
   case V_FOREACH:
      vlog_lower_foreach(g, s, gs);
      break;
   case V_BREAK:
   case V_CONTINUE:
      vlog_lower_jump(g, s, gs);
      break;
   case V_CASE:
      vlog_lower_case(g, s, gs);
      break;
   case V_PREFIX:
   case V_POSTFIX:
      vlog_lower_rvalue(g, s);
      break;
   case V_RETURN:
      vlog_lower_return(g, s);
      break;
   case V_USER_TCALL:
      if (vlog_kind(vlog_ref(s)) == V_FUNC_DECL)
         vlog_lower_func_call(g, s);
      else
         vlog_lower_user_tcall(g, s);
      break;
   case V_VOID_CALL:
      if (vlog_kind(vlog_value(s)) == V_ARRAY_METHOD)
         vlog_lower_array_method(g, vlog_value(s));
      else
         vlog_lower_rvalue(g, vlog_value(s));
      break;
   case V_DISABLE:
      vlog_lower_disable(g, s, gs);
      break;
   case V_FORK:
      vlog_lower_fork(g, s, gs);
      break;
   case V_WAIT:
      if (vlog_has_value(s))
         vlog_lower_wait_object(g, s, gs);
      else
         vlog_lower_wait_fork(g, s);
      break;
   case V_EVENT_TRIGGER:
      vlog_lower_event_trigger(g, s);
      break;
   case V_ASSERT:
      vlog_lower_assert(g, s, gs);
      break;
   case V_DPI_CALL:
      vlog_lower_dpi_call(g, s);
      break;
   case V_SAMPLE:
      vlog_lower_sample(g, s);
      break;
   case V_CHECK:
      vlog_lower_check(g, s, gs);
      break;
   default:
      CANNOT_HANDLE(s);
   }
}

static void vlog_lower_stmts(vlog_gen_t *g, vlog_node_t v, gen_stack_t *gs)
{
   const int nstmts = vlog_stmts(v);
   for (int i = 0; i < nstmts; i++) {
      vlog_lower_stmt(g, vlog_stmt(v, i), gs);

      if (mir_block_finished(g->mu, MIR_NULL_BLOCK))
         return;   // Following statements are not reachable
   }
}

static void vlog_lower_driver(vlog_gen_t *g, vlog_node_t v)
{
   if (vlog_kind(v) == V_CONCAT) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++)
         vlog_lower_driver(g, vlog_param(v, i));
   }
   else {
      vlog_node_t prefix = vlog_longest_static_prefix(v);

      vlog_select_t target = vlog_lower_select(g, prefix);

      mir_value_t nets =
         mir_build_array_ref(g->mu, target.obj, target.dst_offset);

      mir_build_drive_signal(g->mu, nets, target.count);
   }
}

static bool vlog_has_static_sensitivity(vlog_gen_t *g, vlog_node_t v,
                                        vlog_node_t timing)
{
   // True if the process waits only for this event control and the events
   // do not have to be checked by the process itself

   vlog_node_t ctrl = vlog_value(timing);

   const int nparams = vlog_params(ctrl);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(ctrl, i);
      if (vlog_is_computed_event(g, p) || vlog_params(p) > 0)
         return false;
   }

   const int nstmts = vlog_stmts(timing);
   for (int i = 0; i < nstmts; i++) {
      if (vlog_may_suspend(vlog_stmt(timing, i)))
         return false;
   }

   vlog_node_t s0 = vlog_stmt(v, 0);
   if (s0 != timing) {
      // The event control is the last statement in the block
      const int nbody = vlog_stmts(s0) - 1;
      for (int i = 0; i < nbody; i++) {
         if (vlog_may_suspend(vlog_stmt(s0, i)))
            return false;
      }
   }

   return vlog_stmts(v) == 1;
}

static void vlog_find_inputs_cb(vlog_node_t v, void *context)
{
   // Anything not listed here may have an effect other than an assignment
   // or depend on something other than the value of a signal

   find_inputs_t *fi = context;

   switch (vlog_kind(v)) {
   case V_REF:
      if (!vlog_has_ref(v) || vlog_is_string(v)
          || vlog_has_handles(vlog_ref(v)))
         fi->reject = true;
      else {
         switch (vlog_kind(vlog_ref(v))) {
         case V_PORT_DECL:
         case V_NET_DECL:
         case V_VAR_DECL:
         case V_LOCAL_DECL:
            APUSH(fi->refs, v);
            break;
         case V_PARAM_DECL:
         case V_LOCALPARAM:
         case V_ENUM_NAME:
         case V_TYPE_DECL:
         case V_TF_PORT_DECL:
         case V_FUNC_DECL:
            break;
         default:
            fi->reject = true;
         }
      }
      break;
   case V_VAR_DECL:
      // Stored in the module like the other signals
      if (vlog_is_string(v) || vlog_is_handle_object(v))
         fi->reject = true;
      break;
   case V_LOCAL_DECL:
      if (vlog_is_string(v) || vlog_is_handle_object(v))
         fi->reject = true;
      else if (!fi->in_func && !vlog_has_value(v)
               && !(vlog_flags(v) & VLOG_F_AUTOMATIC))
         fi->reject = true;   // Keeps its value until the next run
      hset_insert(fi->seen, v);
      break;
   case V_USER_FCALL:
      if (!vlog_has_ref(v) || vlog_has_value(v)
          || vlog_kind(vlog_ref(v)) != V_FUNC_DECL)
         fi->reject = true;
      else if (!hset_contains(fi->seen, vlog_ref(v))) {
         hset_insert(fi->seen, vlog_ref(v));
         APUSH(fi->funcs, vlog_ref(v));
      }
      break;
   case V_SYS_FCALL:
      switch (vlog_subkind(v)) {
      case V_SYSTF_SIGNED:
      case V_SYSTF_UNSIGNED:
      case V_SYSTF_ISUNKNOWN:
         break;
      default:
         fi->reject = true;
      }
      break;
   case V_ASSERT:
      if (vlog_subkind(v) < V_ASSERT_UNIQUE)
         fi->reject = true;
      break;
   case V_BASSIGN:
   case V_NBASSIGN:
      if (vlog_has_delay(v))
         fi->reject = true;
      break;
   case V_EMPTY:
   case V_SEQ_BLOCK:
   case V_IF:
   case V_COND:
   case V_CASE:
   case V_CASE_ITEM:
   case V_FOR_LOOP:
   case V_FOR_INIT:
   case V_FOR_STEP:
   case V_OP_ASSIGN:
   case V_PREFIX:
   case V_POSTFIX:
   case V_RETURN:
   case V_BREAK:
   case V_CONTINUE:
   case V_NUMBER:
   case V_STRING:
   case V_REAL:
   case V_UNARY:
   case V_BINARY:
   case V_COND_EXPR:
   case V_CONCAT:
   case V_CAST:
   case V_INSIDE:
   case V_VALUE_RANGE:
   case V_PART_SELECT:
   case V_PATTERN_EXPR:
   case V_PATTERN_ITEM:
   case V_LOCALPARAM:
   case V_DATA_TYPE:
   case V_DIMENSION:
   case V_ENUM_DECL:
   case V_ENUM_NAME:
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      break;
   case V_BIT_SELECT:
   case V_MEMBER_REF:
   case V_FUNC_DECL:
   case V_TF_PORT_DECL:
      if (vlog_is_string(v))
         fi->reject = true;
      break;
   default:
      fi->reject = true;
   }
}

static void vlog_lower_inputs(vlog_gen_t *g, vlog_node_t timing)
{
   // The kernel does not need to run the body of a clocked process again if
   // the last run had no effect and all signals it reads or assigns still
   // have the same value.  This is only possible if there is no other state
   // that the body depends on.

   vlog_node_t ctrl = vlog_value(timing);
   const int nparams = vlog_params(ctrl);
   for (int i = 0; i < nparams; i++) {
      if (vlog_subkind(vlog_param(ctrl, i)) == V_EVENT_LEVEL)
         return;   // Not woken without a change
   }

   find_inputs_t fi = { .seen = hset_new(16) };

   const int nstmts = vlog_stmts(timing);
   for (int i = 0; i < nstmts; i++)
      vlog_visit(vlog_stmt(timing, i), vlog_find_inputs_cb, &fi);

   fi.in_func = true;

   for (int i = 0; i < fi.funcs.count && !fi.reject; i++) {
      vlog_node_t func = fi.funcs.items[i];

      const int nports = vlog_ports(func);
      for (int j = 0; j < nports; j++)
         fi.reject |= vlog_subkind(vlog_port(func, j)) != V_PORT_INPUT;

      vlog_node_t *list LOCAL = NULL;
      if (vlog_static_locals(func, &list) > 0)
         fi.reject = true;

      vlog_visit(func, vlog_find_inputs_cb, &fi);
   }

   unsigned nsignals = 0;
   for (int i = 0; i < fi.refs.count && !fi.reject; i++) {
      vlog_node_t d = vlog_ref(fi.refs.items[i]);
      if (hset_contains(fi.seen, d))
         continue;   // Local variable or the same signal

      hset_insert(fi.seen, d);

      int hops;
      vlog_node_t var = vlog_kind(d) == V_PORT_DECL ? vlog_ref(d) : d;
      mir_value_t ptr = mir_search_object(g->mu, var, &hops);
      if (mir_is_null(ptr) || hops == 0) {
         fi.reject = true;
         break;
      }

      ptr = mir_build_var_upref(g->mu, hops, ptr.id);
      if (!mir_points_to(g->mu, ptr, MIR_TYPE_SIGNAL))
         fi.reject = true;   // Not stored in a signal

      fi.refs.items[nsignals++] = fi.refs.items[i];
   }

   if (!fi.reject) {
      for (int i = 0; i < nsignals; i++)
         vlog_lower_sensitivity(g, fi.refs.items[i]);
   }

   hset_free(fi.seen);
   ACLEAR(fi.refs);
   ACLEAR(fi.funcs);
}

static bool vlog_runs_at_start(vlog_node_t v)
{
   // With variables which start at zero the inputs of combinational logic
   // may never change so its procedures must run once.  An explicit list of
   // events is only triggered by variables without an initial value.

   if (!opt_get_int(OPT_INIT_ZERO) || vlog_subkind(v) != V_ALWAYS_PLAIN)
      return false;

   vlog_node_t s0 = vlog_stmt(v, 0);
   if (vlog_kind(s0) != V_TIMING)
      return false;

   vlog_node_t ctrl = vlog_value(s0);
   if (vlog_kind(ctrl) != V_EVENT_CONTROL)
      return false;

   bool changes = false;
   const int nparams = vlog_params(ctrl);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t e = vlog_param(ctrl, i);
      if (vlog_kind(e) != V_EVENT || vlog_subkind(e) != V_EVENT_LEVEL)
         return false;

      if (loc_eq(vlog_loc(e), vlog_loc(ctrl)))
         changes = true;   // Added by vlog-simp.c for "@*"
      else {
         vlog_node_t d = vlog_shape_of(vlog_value(e)).decl;
         changes |= d == NULL || vlog_kind(d) != V_VAR_DECL
            || !vlog_has_value(d);
      }

      vlog_node_t type = vlog_get_type(vlog_value(e));
      if (type != NULL && vlog_kind(type) == V_DATA_TYPE
          && vlog_subkind(type) == DT_EVENT)
         return false;
   }

   return changes;
}

static bool vlog_has_virtual_refs(vlog_node_t v)
{
   hset_t *set = vlog_virtual_prefixes(v);
   if (set == NULL)
      return false;

   hset_free(set);
   return true;
}

static void vlog_lower_always(vlog_gen_t *g, vlog_node_t v)
{
   vlog_find_shared(g, v);

   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   vlog_lower_new_checks(g, v);

   vlog_node_t s0 = vlog_stmt(v, 0);

   // The implicit event control of these is after the statement
   const vlog_always_kind_t kind = vlog_subkind(v);
   if (kind == V_ALWAYS_COMB || kind == V_ALWAYS_LATCH) {
      if (vlog_kind(s0) == V_SEQ_BLOCK && vlog_stmts(s0) > 0)
         s0 = vlog_stmt(s0, vlog_stmts(s0) - 1);
   }

   if (vlog_kind(s0) == V_TIMING) {
      // Cache the event control trigger once on reset to avoid
      // regenerating it on each invocation
      vlog_node_t ctrl = vlog_value(s0);
      if (vlog_kind(ctrl) == V_EVENT_CONTROL
          && vlog_params(ctrl) > 0
          && vlog_variable_event(ctrl) == NULL
          && !vlog_has_virtual_refs(ctrl)) {
         mir_value_t trigger_var = vlog_lower_trigger_var(g, ctrl);

         if (!mir_is_null(trigger_var)
             && vlog_has_static_sensitivity(g, v, s0)) {
            mir_value_t trigger = mir_build_load(g->mu, trigger_var);
            mir_build_sched_event(g->mu, trigger, MIR_NULL_VALUE);
            g->armed = ctrl;

            if (s0 == vlog_stmt(v, 0))
               vlog_lower_inputs(g, s0);
         }
      }
   }

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   mir_block_t loop_bb = start_bb;
   if (vlog_runs_at_start(v)) {
      g->skipped = vlog_value(vlog_stmt(v, 0));
      g->first = mir_add_block(g->mu);
      mir_build_jump(g->mu, g->first);

      loop_bb = mir_add_block(g->mu);
      mir_set_cursor(g->mu, loop_bb, MIR_APPEND);
   }

   gen_stack_t gs = {};

   vlog_lower_stmts(g, v, &gs);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_jump(g->mu, loop_bb);
}

static void vlog_find_self_cb(vlog_node_t v, void *ctx)
{
   bool *found = ctx;
   *found |= vlog_subkind(v) == V_METHOD_PROCESS_SELF;
}

static void vlog_lower_initial(vlog_gen_t *g, vlog_node_t v)
{
   vlog_find_shared(g, v);

   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   gen_stack_t gs = {};

   vlog_lower_stmts(g, v, &gs);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK)) {
      bool has_self = false;
      vlog_visit_only(v, vlog_find_self_cb, &has_self, V_METHOD_CALL);

      if (has_self || (vlog_flags(v) & VLOG_F_PROGRAM))
         vlog_lower_fork_control(g, FORK_END, MIR_NULL_VALUE, 0);

      mir_build_return(g->mu, MIR_NULL_VALUE);
   }
}

static void vlog_lower_final(vlog_gen_t *g, vlog_node_t v)
{
   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   // Called once by model_finish

   gen_stack_t gs = {};

   vlog_lower_stmts(g, v, &gs);

   if (!mir_block_finished(g->mu, MIR_NULL_BLOCK))
      mir_build_return(g->mu, MIR_NULL_VALUE);
}

static void vlog_lower_sensitivity(vlog_gen_t *g, vlog_node_t v)
{
   const vlog_kind_t kind = vlog_kind(v);
   switch (kind) {
   case V_REF:
   case V_HIER_REF:
      {
         switch (vlog_kind(vlog_ref(v))) {
         case V_ENUM_NAME:
         case V_SPECPARAM:
         case V_TYPE_DECL:
            break;
         case V_LOCAL_DECL:
            {
               int hops;
               mir_value_t var = mir_search_object(g->mu, vlog_ref(v), &hops);
               if (mir_is_null(var))
                  break;   // Iterator of an array method
            }
            // Fall-through
         case V_PORT_DECL:
         case V_NET_DECL:
         case V_VAR_DECL:
            {
               mir_type_t t_offset = mir_offset_type(g->mu);

               vlog_check_watch(v);

               if (vlog_is_watched(vlog_ref(v))) {
                  mir_value_t event = vlog_watched_event(g, vlog_ref(v));
                  mir_build_sched_event(g->mu, event,
                                        mir_const(g->mu, t_offset, 1));
                  break;
               }

               vlog_select_t lvalue = vlog_lower_select(g, v);
               mir_value_t count = mir_const(g->mu, t_offset, lvalue.size);
               mir_build_sched_event(g->mu, lvalue.obj, count);
            }
            break;
         case V_PARAM_DECL:
         case V_LOCALPARAM:
            break;
         default:
            CANNOT_HANDLE(v);
         }
      }
      break;
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      {
         vlog_node_t prefix = vlog_longest_static_prefix(v);
         if (prefix == v) {
            vlog_select_t lvalue = vlog_lower_select(g, v);

            mir_value_t nets;
            if (vlog_lower_event_nets(g, &lvalue, &nets))
               mir_build_sched_event(g->mu, nets, lvalue.count);
         }
         else if (prefix != NULL)
            vlog_lower_sensitivity(g, prefix);

         // The prefix may also be a select with variable indexes
         for (vlog_node_t it = v; is_select(it); it = vlog_value(it)) {
            switch (vlog_kind(it)) {
            case V_BIT_SELECT:
               {
                  const int nparams = vlog_params(it);
                  for (int i = 0; i < nparams; i++)
                     vlog_lower_sensitivity(g, vlog_param(it, i));
               }
               break;
            case V_PART_SELECT:
               vlog_lower_sensitivity(g, vlog_left(it));
               break;
            default:
               break;
            }
         }
      }
      break;
   case V_NUMBER:
   case V_STRING:
   case V_REAL:
   case V_NULL:
      break;
   case V_BINARY:
      vlog_lower_sensitivity(g, vlog_left(v));
      vlog_lower_sensitivity(g, vlog_right(v));
      break;
   case V_INSIDE:
   case V_METHOD_CALL:
   case V_ARRAY_METHOD:
      {
         vlog_lower_sensitivity(g, vlog_value(v));

         if (kind == V_ARRAY_METHOD && vlog_has_left(v))
            vlog_lower_sensitivity(g, vlog_left(v));

         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            vlog_lower_sensitivity(g, vlog_param(v, i));
      }
      break;
   case V_VALUE_RANGE:
      vlog_lower_sensitivity(g, vlog_left(v));
      vlog_lower_sensitivity(g, vlog_right(v));
      break;
   case V_EMPTY:
      break;
   case V_OP_ASSIGN:
      if (vlog_subkind(v) != V_ASSIGN_EQUALS)
         vlog_lower_sensitivity(g, vlog_target(v));
      // Fall-through
   case V_UNARY:
   case V_CAST:
      vlog_lower_sensitivity(g, vlog_value(v));
      break;
   case V_COND_EXPR:
      vlog_lower_sensitivity(g, vlog_value(v));
      vlog_lower_sensitivity(g, vlog_left(v));
      vlog_lower_sensitivity(g, vlog_right(v));
      break;
   case V_SYS_FCALL:
      if (vlog_is_type_query(vlog_subkind(v))) {
         // Argument is not evaluated but a dynamic array has a size
         if (vlog_params(v) > 0 && vlog_is_dynamic(vlog_param(v, 0)))
            vlog_lower_sensitivity(g, vlog_param(v, 0));

         break;
      }
      // Fall-through
   case V_CONCAT:
   case V_STREAM:
   case V_USER_FCALL:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            vlog_lower_sensitivity(g, vlog_param(v, i));
      }
      break;
   case V_PATTERN_EXPR:
      {
         const int nparams = vlog_params(v);
         for (int i = 0; i < nparams; i++)
            vlog_lower_sensitivity(g, vlog_right(vlog_param(v, i)));
      }
      break;
   default:
      CANNOT_HANDLE(v);
   }
}

static mir_value_t vlog_lower_transition_delay(vlog_gen_t *g,
                                               vlog_node_t delay,
                                               mir_value_t value)
{
   // Select the rise, fall or turn-off delay of a continuous assignment
   // from the new value, see IEEE 1800-2023 section 10.3.3

   mir_type_t t_time = mir_time_type(g->mu);
   mir_type_t type = mir_get_type(g->mu, value);
   const int size = mir_get_size(g->mu, type);

   mir_value_t rise = vlog_lower_time(g, vlog_value(delay));
   mir_value_t fall = vlog_lower_time(g, vlog_param(delay, 0));

   mir_value_t turnoff;
   if (vlog_params(delay) > 1)
      turnoff = vlog_lower_time(g, vlog_param(delay, 1));
   else {
      mir_value_t less = mir_build_cmp(g->mu, MIR_CMP_LT, rise, fall);
      turnoff = mir_build_select(g->mu, t_time, less, rise, fall);
   }

   mir_value_t zero = vlog_lower_zero(g, type);
   mir_value_t zero_vec =
      mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, value, zero);
   mir_value_t is_zero = vlog_lower_test(g, zero_vec);

   // Sign extension copies a single Z bit into every bit
   mir_type_t t_z1 = mir_vec4_type(g->mu, 1, true);
   mir_type_t t_zn = mir_vec4_type(g->mu, size, true);
   mir_value_t z1 = mir_const_vec(g->mu, t_z1, 0, 1);
   mir_value_t highz = mir_build_cast(g->mu, type,
                                      mir_build_cast(g->mu, t_zn, z1));
   mir_value_t highz_vec =
      mir_build_binary(g->mu, MIR_VEC_CASE_EQ, type, value, highz);
   mir_value_t is_highz = vlog_lower_test(g, highz_vec);

   mir_value_t up = rise;
   if (size == 1 && mir_is(g->mu, value, MIR_TYPE_VEC4)) {
      // The smallest delay is used for a transition of a scalar to X, see
      // table 28-9 in 1800-2023 section 28.16
      mir_value_t least = vlog_lower_min_time(g, rise, fall);
      if (vlog_params(delay) > 1)
         least = vlog_lower_min_time(g, least, turnoff);

      mir_value_t known = mir_build_defined(g->mu, value);
      up = mir_build_select(g->mu, t_time, known, rise, least);
   }

   mir_value_t other = mir_build_select(g->mu, t_time, is_highz, turnoff, up);
   return mir_build_select(g->mu, t_time, is_zero, fall, other);
}

static mir_value_t vlog_lower_delay3(vlog_gen_t *g, vlog_node_t delay,
                                     mir_value_t value)
{
   assert(vlog_kind(delay) == V_DELAY_CONTROL);

   if (vlog_params(delay) > 0)
      return vlog_lower_transition_delay(g, delay, value);
   else
      return vlog_lower_time(g, vlog_value(delay));
}

static uint8_t vlog_target_strength(vlog_node_t v)
{
   // The value of a variable does not include the strength

   if (vlog_kind(v) == V_CONCAT) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         if (vlog_target_strength(vlog_param(v, i)) != 0)
            return ST_STRONG;
      }

      return 0;
   }
   else
      return vlog_is_net(v) ? ST_STRONG : 0;
}

static vlog_node_t vlog_path_net(vlog_node_t v)
{
   // The net assigned by a continuous assignment to this expression if it
   // is at the end of a module path

   if (opt_get_int(OPT_NO_SPECIFY))
      return NULL;

   for (;;) {
      switch (vlog_kind(v)) {
      case V_BIT_SELECT:
      case V_PART_SELECT:
         v = vlog_value(v);
         break;
      case V_REF:
      case V_PORT_DECL:
         if (!vlog_has_ref(v))
            return NULL;

         v = vlog_ref(v);
         break;
      case V_NET_DECL:
         return vlog_has_delay(v) ? v : NULL;
      default:
         return NULL;
      }
   }
}

static bool vlog_has_path_delay(vlog_node_t v)
{
   if (vlog_kind(v) == V_CONCAT) {
      const int nparams = vlog_params(v);
      for (int i = 0; i < nparams; i++) {
         if (vlog_has_path_delay(vlog_param(v, i)))
            return true;
      }

      return false;
   }
   else
      return vlog_path_net(v) != NULL;
}

static mir_value_t vlog_lower_edge(vlog_gen_t *g, mir_value_t nets,
                                   v_event_kind_t edge)
{
   // True if the last change of the net was this kind of transition: see
   // 1800-2023 section 9.4.2

   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);

   mir_value_t cur_ptr = mir_build_resolved(g->mu, nets);
   mir_value_t cur_packed =
      mir_build_pack(g->mu, t_logic, mir_build_load(g->mu, cur_ptr));
   mir_value_t cur = mir_build_unpack(g->mu, cur_packed, 0, MIR_NULL_VALUE);

   mir_value_t last_ptr = mir_build_last_value(g->mu, nets);
   mir_value_t last_packed =
      mir_build_pack(g->mu, t_logic, mir_build_load(g->mu, last_ptr));
   mir_value_t last = mir_build_unpack(g->mu, last_packed, 0, MIR_NULL_VALUE);

   mir_type_t type = mir_get_type(g->mu, cur);
   const int from = (edge == V_EVENT_POSEDGE) ? LOGIC_0 : LOGIC_1;
   const int to = (edge == V_EVENT_POSEDGE) ? LOGIC_1 : LOGIC_0;
   mir_value_t from_k = mir_const(g->mu, type, from);
   mir_value_t to_k = mir_const(g->mu, type, to);

   mir_value_t leave =
      mir_build_and(g->mu, mir_build_cmp(g->mu, MIR_CMP_EQ, last, from_k),
                    mir_build_cmp(g->mu, MIR_CMP_NEQ, cur, from_k));
   mir_value_t enter =
      mir_build_and(g->mu, mir_build_cmp(g->mu, MIR_CMP_EQ, cur, to_k),
                    mir_build_cmp(g->mu, MIR_CMP_NEQ, last, to_k));

   return mir_build_or(g->mu, leave, enter);
}

static mir_value_t vlog_lower_min_time(vlog_gen_t *g, mir_value_t a,
                                       mir_value_t b)
{
   mir_value_t less = mir_build_cmp(g->mu, MIR_CMP_LT, a, b);
   return mir_build_select(g->mu, mir_time_type(g->mu), less, a, b);
}

static mir_value_t vlog_lower_max_time(vlog_gen_t *g, mir_value_t a,
                                       mir_value_t b)
{
   mir_value_t less = mir_build_cmp(g->mu, MIR_CMP_LT, a, b);
   return mir_build_select(g->mu, mir_time_type(g->mu), less, b, a);
}

enum { T01, T10, T0Z, TZ1, T1Z, TZ0, T0X, TX1, T1X, TX0, TXZ, TZX };

static void vlog_lower_path_values(vlog_gen_t *g, vlog_node_t path,
                                   mir_value_t t[12])
{
   // Delays of a module path for each transition

   vlog_node_t delay = vlog_delay(path);
   const int ndelays = 1 + vlog_params(delay);

   mir_value_t given[12];
   assert(ndelays <= 12);
   given[0] = vlog_lower_time(g, vlog_value(delay));
   for (int i = 1; i < ndelays; i++)
      given[i] = vlog_lower_time(g, vlog_param(delay, i - 1));

   static const uint8_t map1[] = { 0, 0, 0, 0, 0, 0 };
   static const uint8_t map2[] = { 0, 1, 0, 0, 1, 1 };
   static const uint8_t map3[] = { 0, 1, 2, 0, 2, 1 };
   static const uint8_t map6[] = { 0, 1, 2, 3, 4, 5 };

   const uint8_t *map;
   switch (ndelays) {
   case 1:  map = map1; break;
   case 2:  map = map2; break;
   case 3:  map = map3; break;
   default: map = map6; break;
   }

   for (int i = 0; i < 6; i++)
      t[i] = given[map[i]];

   if (ndelays == 12) {
      for (int i = 6; i < 12; i++)
         t[i] = given[i];
   }
   else {
      // Transitions to X are as early as possible and from X as late as
      // possible, see table 30-4
      t[T0X] = vlog_lower_min_time(g, t[T01], t[T0Z]);
      t[TX1] = vlog_lower_max_time(g, t[T01], t[TZ1]);
      t[T1X] = vlog_lower_min_time(g, t[T10], t[T1Z]);
      t[TX0] = vlog_lower_max_time(g, t[T10], t[TZ0]);
      t[TXZ] = vlog_lower_max_time(g, t[T1Z], t[T0Z]);
      t[TZX] = vlog_lower_min_time(g, t[TZ1], t[TZ0]);
   }
}

static mir_value_t vlog_sdf_table(vlog_gen_t *g, vlog_node_t v, unsigned pos)
{
   // Pointer to an element of the table of delays or limits made by
   // vlog_lower_sdf_tables or null if the design does not use SDF files

   int hops;
   mir_value_t var = mir_search_object(g->mu, v, &hops);
   if (mir_is_null(var))
      return var;

   return mir_build_array_ref(g->mu, mir_build_var_upref(g->mu, hops, var.id),
                              mir_const(g->mu, mir_offset_type(g->mu), pos));
}

static mir_value_t vlog_lower_path_transition(vlog_gen_t *g, vlog_node_t path,
                                              mir_value_t table,
                                              const mir_value_t old[4],
                                              const mir_value_t new[4])
{
   // Select the delay for a transition, see 1800-2023 section 30.5.  The
   // arrays are true when the value is 0, 1, Z and X.

   mir_value_t t[12];
   if (mir_is_null(table))
      vlog_lower_path_values(g, path, t);
   else {
      mir_type_t t_offset = mir_offset_type(g->mu);
      for (int i = 0; i < 12; i++)
         t[i] = mir_build_load(
            g->mu, mir_build_array_ref(g->mu, table,
                                       mir_const(g->mu, t_offset, i)));
   }

   mir_type_t t_time = mir_time_type(g->mu);

#define SELECT(cond, a, b) mir_build_select(g->mu, t_time, (cond), (a), (b))
   mir_value_t to0 = SELECT(old[2], t[TZ0], SELECT(old[3], t[TX0], t[T10]));
   mir_value_t to1 = SELECT(old[2], t[TZ1], SELECT(old[3], t[TX1], t[T01]));
   mir_value_t toz = SELECT(old[0], t[T0Z], SELECT(old[3], t[TXZ], t[T1Z]));
   mir_value_t tox = SELECT(old[0], t[T0X], SELECT(old[2], t[TZX], t[T1X]));

   return SELECT(new[0], to0, SELECT(new[1], to1, SELECT(new[2], toz, tox)));
#undef SELECT
}

static void vlog_lower_logic_tests(vlog_gen_t *g, mir_value_t byte,
                                   mir_value_t tests[4])
{
   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);
   mir_value_t packed = mir_build_pack(g->mu, t_logic, byte);

   static const uint8_t bits[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
   for (int i = 0; i < 4; i++) {
      mir_value_t k = mir_const_vec(g->mu, t_logic, bits[i][0], bits[i][1]);
      tests[i] = vlog_lower_test(
         g, mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_logic, packed, k));
   }
}

static mir_value_t vlog_lower_path_condition(vlog_gen_t *g, vlog_node_t path)
{
   // The path is also active if the condition is X or Z, see 1800-2023
   // section 30.4.4

   mir_value_t value = vlog_lower_rvalue(g, vlog_value(path));
   mir_type_t t_value =
      mir_vec4_type(g->mu, mir_get_size(g->mu, mir_get_type(g->mu, value)),
                    false);
   mir_value_t not =
      mir_build_unary(g->mu, MIR_VEC_LOG_NOT, t_value,
                      vlog_lower_cast(g, t_value, value));
   return mir_build_not(g->mu, vlog_lower_test(g, not));
}

static bool vlog_path_has_input(vlog_node_t path, vlog_node_t term)
{
   vlog_node_t prefix = term;
   while (vlog_kind(prefix) == V_BIT_SELECT
          || vlog_kind(prefix) == V_PART_SELECT)
      prefix = vlog_value(prefix);

   int64_t left, right;
   vlog_path_terminal(term, &left, &right);

   const int nparams = vlog_params(path);
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(path, i);
      if (vlog_kind(p) == V_EVENT)
         p = vlog_value(p);

      int64_t pleft, pright;
      vlog_path_terminal(p, &pleft, &pright);

      while (vlog_kind(p) == V_BIT_SELECT || vlog_kind(p) == V_PART_SELECT)
         p = vlog_value(p);

      if (vlog_kind(p) == V_REF && vlog_kind(prefix) == V_REF
          && vlog_ident(p) == vlog_ident(prefix)
          && MAX(pleft, pright) >= MIN(left, right)
          && MIN(pleft, pright) <= MAX(left, right))
         return true;
   }

   return false;
}

static mir_value_t vlog_lower_path_delay(vlog_gen_t *g, vlog_node_t net,
                                         unsigned pos, mir_value_t nets,
                                         mir_value_t byte)
{
   // Of the paths that end at this bit use those with the most recent
   // transition at the input, and the shortest delay of these: see
   // 1800-2023 section 30.5.3

   mir_type_t t_time = mir_time_type(g->mu);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_time, 0);

   mir_value_t old[4], new[4];
   vlog_lower_logic_tests(
      g, mir_build_load(g->mu, mir_build_resolved(g->mu, nets)), old);
   vlog_lower_logic_tests(g, byte, new);

   mir_value_t elapsed = mir_const(g->mu, t_time, INT64_MAX), delay = zero;

   vlog_node_t list = vlog_delay(net);
   assert(vlog_kind(list) == V_PATH_DELAY);

   const int npaths = vlog_params(list);
   mir_value_t *conds LOCAL = xcalloc_array(npaths, sizeof(mir_value_t));

   for (int i = 0; i < npaths; i++) {
      vlog_node_t path = vlog_param(list, i);
      conds[i] = MIR_NULL_VALUE;
      if (vlog_has_value(path) && vlog_kind(vlog_value(path)) != V_EMPTY)
         conds[i] = vlog_lower_path_condition(g, path);
   }

   for (int i = 0; i < npaths; i++) {
      vlog_node_t path = vlog_param(list, i);
      const bool parallel = vlog_subkind(path) == V_PATH_PARALLEL;

      // Find which bit at the end of the path this is
      int64_t bit = -1;
      unsigned before = 0;    // Bits of the terminals before this one
      const int nstmts = vlog_stmts(path);
      for (int j = 0; j < nstmts && bit == -1; j++) {
         vlog_node_t term = vlog_stmt(path, j);

         int64_t left, right;
         const unsigned size = vlog_path_terminal(term, &left, &right);

         if (vlog_path_net(term) == net) {
            vlog_select_t s = vlog_lower_select(g, term);
            int64_t first;
            if (mir_get_const(g->mu, s.dst_offset, &first)
                && pos >= first && pos < first + s.size)
               bit = pos - first;
         }

         if (bit == -1)
            before += size;
      }

      if (bit == -1)
         continue;

      const bool ifnone =
         vlog_has_value(path) && vlog_kind(vlog_value(path)) == V_EMPTY;

      const int nparams = vlog_params(path);
      mir_value_t value = MIR_NULL_VALUE;
      for (int j = 0; j < nparams; j++) {
         mir_value_t table =
            vlog_sdf_table(g, path, ((before + bit) * nparams + j) * 12);
         if (!mir_is_null(table) || mir_is_null(value))
            value = vlog_lower_path_transition(g, path, table, old, new);

         vlog_node_t term = vlog_param(path, j);
         v_event_kind_t edge = V_EVENT_LEVEL;
         if (vlog_kind(term) == V_EVENT) {
            edge = vlog_subkind(term);
            term = vlog_value(term);
         }

         vlog_select_t s = vlog_lower_select(g, term);
         if (!mir_is_signal(g->mu, s.obj))
            continue;

         mir_value_t input = mir_build_array_ref(g->mu, s.obj, s.dst_offset);
         unsigned count = s.size;
         if (parallel) {
            if (bit < s.size)
               input = mir_build_array_ref(g->mu, input,
                                           mir_const(g->mu, t_offset, bit));
            count = 1;
         }

         mir_value_t last =
            mir_build_last_event(g->mu, input,
                                 mir_const(g->mu, t_offset, count));

         mir_value_t sooner = mir_build_cmp(g->mu, MIR_CMP_LT, last, elapsed);
         mir_value_t same = mir_build_cmp(g->mu, MIR_CMP_EQ, last, elapsed);
         mir_value_t shorter = mir_build_cmp(g->mu, MIR_CMP_LT, value, delay);
         mir_value_t take =
            mir_build_or(g->mu, sooner, mir_build_and(g->mu, same, shorter));

         if (!mir_is_null(conds[i]))
            take = mir_build_and(g->mu, take, conds[i]);

         // Only if there is no active path from the same input, see
         // 1800-2023 section 30.4.4.4
         for (int k = 0; ifnone && k < npaths; k++) {
            if (!mir_is_null(conds[k])
                && vlog_path_has_input(vlog_param(list, k), term))
               take = mir_build_and(g->mu, take,
                                    mir_build_not(g->mu, conds[k]));
         }

         if (count == 1
             && (edge == V_EVENT_POSEDGE || edge == V_EVENT_NEGEDGE))
            take = mir_build_and(g->mu, take,
                                 vlog_lower_edge(g, input, edge));

         elapsed = mir_build_select(g->mu, t_time, take, last, elapsed);
         delay = mir_build_select(g->mu, t_time, take, value, delay);
      }
   }

   // Part of the delay has passed if the input changed earlier
   mir_value_t late = mir_build_cmp(g->mu, MIR_CMP_LEQ, delay, elapsed);
   mir_value_t remain =
      mir_build_sub(g->mu, t_time, delay,
                    mir_build_select(g->mu, t_time, late, zero, elapsed));
   return mir_build_select(g->mu, t_time, late, zero, remain);
}

static bool vlog_lower_path_drive(vlog_gen_t *g, vlog_node_t target,
                                  const vlog_select_t *lvalue,
                                  mir_value_t src, mir_value_t after)
{
   // Each bit of an output with module paths has its own delay

   vlog_node_t net = vlog_path_net(target);
   int64_t offset, count;
   if (net == NULL || !mir_get_const(g->mu, lvalue->dst_offset, &offset)
       || !mir_get_const(g->mu, lvalue->count, &count))
      return false;

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_value_t one = mir_const(g->mu, t_offset, 1);

   for (int i = 0; i < count; i++) {
      mir_value_t nets =
         mir_build_array_ref(g->mu, lvalue->obj,
                             mir_const(g->mu, t_offset, offset + i));

      mir_value_t ptr = src, byte = src;
      if (mir_is(g->mu, src, MIR_TYPE_POINTER)) {
         ptr = mir_build_array_ref(g->mu, src, mir_const(g->mu, t_offset, i));
         byte = mir_build_load(g->mu, ptr);
      }

      mir_value_t delay = vlog_lower_path_delay(g, net, offset + i, nets, byte);

      // The longer of the delays is used, see 1800-2023 section 30.6
      if (!mir_is_null(after))
         delay = vlog_lower_max_time(g, delay, after);

      mir_build_sched_waveform(g->mu, nets, one, byte, delay, delay);
   }

   return true;
}

static mir_block_t vlog_lower_initial_driver(vlog_gen_t *g, vlog_node_t target,
                                             uint8_t strength)
{
   // The value of a driver is unknown until the first delay has expired.
   // Returns the block where the process continues.

   unsigned nlvalues = 1, targetsz = 0;
   vlog_select_t lvalue1, *lvalues = &lvalue1;
   if (vlog_kind(target) == V_CONCAT) {
      nlvalues = vlog_count_lvalues(target);
      lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));

      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, NULL, &index);
      assert(index == nlvalues);
   }
   else
      lvalue1 = vlog_lower_select(g, target);

   for (int i = 0; i < nlvalues; i++)
      targetsz = MAX(targetsz, lvalues[i].size);

   if (vlog_is_net(target) && !vlog_is_real(target)) {
      // Sign extension copies a single X bit into every bit
      mir_type_t t_x1 = mir_vec4_type(g->mu, 1, true);
      mir_type_t t_xn = mir_vec4_type(g->mu, targetsz, true);
      mir_value_t x1 = mir_const_vec(g->mu, t_x1, 1, 1);

      mir_value_t tmp = MIR_NULL_VALUE;
      if (targetsz != 1) {
         mir_type_t t_elem = mir_logic_type(g->mu);
         mir_type_t t_array = mir_carray_type(g->mu, targetsz, t_elem);
         tmp = vlog_get_temp(g, t_array);
      }

      mir_value_t unpacked =
         mir_build_unpack(g->mu, mir_build_cast(g->mu, t_xn, x1),
                          strength, tmp);

      for (int i = 0; i < nlvalues; i++) {
         mir_value_t nets = mir_build_array_ref(g->mu, lvalues[i].obj,
                                                lvalues[i].dst_offset);
         mir_build_put_driver(g->mu, nets, lvalues[i].count, unpacked);
      }
   }

   if (lvalues != &lvalue1)
      free(lvalues);

   mir_block_t next_bb = mir_add_block(g->mu);
   mir_build_jump(g->mu, next_bb);
   mir_set_cursor(g->mu, next_bb, MIR_APPEND);
   return next_bb;
}

static bool vlog_get_static_nets(vlog_gen_t *g, vlog_node_t v,
                                 vlog_select_t *result)
{
   // True if the expression is a vector made of adjacent elements of a
   // signal which are known during elaboration

   switch (vlog_kind(v)) {
   case V_REF:
   case V_BIT_SELECT:
   case V_PART_SELECT:
   case V_MEMBER_REF:
      break;
   default:
      return false;
   }

   if (vlog_longest_static_prefix(v) != v || vlog_is_array(v)
       || vlog_is_real(v) || vlog_is_string(v))
      return false;

   *result = vlog_lower_select(g, v);

   switch (mir_get_class(g->mu, result->type)) {
   case MIR_TYPE_VEC2:
   case MIR_TYPE_VEC4:
      break;
   default:
      return false;
   }

   int64_t count, dst_offset, src_offset = 0;
   return mir_is_signal(g->mu, result->obj)
      && mir_get_const(g->mu, result->count, &count)
      && count == result->size
      && mir_get_const(g->mu, result->dst_offset, &dst_offset)
      && (mir_is_null(result->src_offset)
          || mir_get_const(g->mu, result->src_offset, &src_offset))
      && src_offset == 0;
}

static bool vlog_is_pulled_net(vlog_node_t d);
static bool vlog_is_wired_net(vlog_node_t v);

static bool vlog_has_instances(vlog_node_t body)
{
   const int nstmts = vlog_stmts(body);
   for (int i = 0; i < nstmts; i++) {
      switch (vlog_kind(vlog_stmt(body, i))) {
      case V_INST_LIST:
      case V_GEN_BLOCK:
      case V_IF_GENERATE:
      case V_FOR_GENERATE:
         return true;
      default:
         break;
      }
   }

   return false;
}

static bool vlog_is_sdf_port(vlog_node_t port)
{
   // True if an SDF file can set the delay from the driver to this port

   if (!opt_get_int(OPT_SDF_ANNOTATE))
      return false;

   return vlog_subkind(port) != V_PORT_INOUT
      && vlog_is_net(port)
      && !vlog_is_wired_net(vlog_ref(port))
      && !vlog_is_pulled_net(vlog_ref(port))
      && !vlog_is_array(port)
      && !vlog_is_real(port);
}

static bool vlog_lower_copy_nets(vlog_gen_t *g, const vlog_select_t *target,
                                 const vlog_select_t *source, uint8_t strength,
                                 int kind)
{
   // The kernel can copy the value itself if no conversion is required

   if (target->size != source->size)
      return false;
   else if (mir_get_class(g->mu, target->type) == MIR_TYPE_VEC2
            && mir_get_class(g->mu, source->type) != MIR_TYPE_VEC2)
      return false;

   mir_value_t to =
      mir_build_array_ref(g->mu, target->obj, target->dst_offset);
   mir_value_t from =
      mir_build_array_ref(g->mu, source->obj, source->dst_offset);

   // A negative delay means the driver changes immediately and in that
   // case the pulse rejection limit is the strength
   mir_type_t t_time = mir_time_type(g->mu);
   mir_build_transfer_signal(g->mu, to, from, target->count,
                             mir_const(g->mu, t_time, strength),
                             mir_const(g->mu, t_time, kind));
   return true;
}

static bool vlog_lower_copy_concat(vlog_gen_t *g, const vlog_select_t *port,
                                   vlog_node_t v)
{
   // An SDF file can set the delay to each bit of a port which is connected
   // to a concatenation of nets

   if (vlog_kind(v) != V_CONCAT || vlog_has_value(v))
      return false;

   const int nparams = vlog_params(v);
   vlog_select_t *parts LOCAL = xmalloc_array(nparams, sizeof(vlog_select_t));

   unsigned total = 0;
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (!vlog_is_net(p) || !vlog_get_static_nets(g, p, &(parts[i]))
          || !mir_equals(parts[i].type, mir_vec4_type(g->mu, parts[i].size,
                                                      false)))
         return false;

      total += parts[i].size;
   }

   if (total != port->size)
      return false;

   mir_type_t t_offset = mir_offset_type(g->mu);
   unsigned pos = 0;
   for (int i = 0; i < nparams; i++) {
      vlog_select_t to = {
         .obj        = port->obj,
         .size       = parts[i].size,
         .dst_offset = mir_const(g->mu, t_offset, pos),
         .count      = mir_const(g->mu, t_offset, parts[i].size),
         .src_offset = mir_const(g->mu, t_offset, 0),
         .type       = parts[i].type,
      };

      vlog_lower_copy_nets(g, &to, &(parts[i]), 0, TRANSFER_INPUT);
      pos += parts[i].size;
   }

   return true;
}

static mir_value_t vlog_lower_delayed_signal(vlog_gen_t *g, vlog_node_t v)
{
   // The delay of a delayed signal of $setuphold or $recrem with the
   // limits from the SDF files: see add_delayed_nets in vlog-parse.c

   mir_type_t t_time = mir_time_type(g->mu);
   mir_value_t zero = mir_const(g->mu, t_time, 0), limit = zero;

   const int nparams = vlog_params(v);
   for (int i = 1; i < nparams; i++) {
      mir_value_t table = vlog_sdf_table(g, vlog_param(v, i), 0);
      assert(!mir_is_null(table));

      mir_value_t value = mir_build_load(g->mu, table);
      mir_value_t less = mir_build_cmp(g->mu, MIR_CMP_LT, value, limit);
      limit = mir_build_select(g->mu, t_time, less, value, limit);
   }

   mir_value_t precision =
      mir_const(g->mu, t_time, number_integer(vlog_number(vlog_param(v, 0))));
   mir_value_t after = mir_build_sub(g->mu, t_time, precision, limit);
   mir_value_t cmp = mir_build_cmp(g->mu, MIR_CMP_LT, limit, zero);
   return mir_build_select(g->mu, t_time, cmp, after, zero);
}

static void vlog_lower_assign_process(vlog_gen_t *g, vlog_node_t v)
{
   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   vlog_node_t target = vlog_target(v);

   // The first parameter of a delayed signal of a timing check is the
   // time precision
   const bool tcheck =
      vlog_params(v) > 0 && vlog_kind(vlog_param(v, 0)) != V_STRENGTH;
   const bool no_delay = tcheck && opt_get_int(OPT_NO_SPECIFY);
   const bool sdf =
      tcheck && !no_delay && opt_get_int(OPT_SDF_ANNOTATE);
   const bool has_delay = (vlog_has_delay(v) && !no_delay) || sdf;

   uint8_t strength = vlog_target_strength(target);
   if (strength != 0 && vlog_params(v) > 0 && !tcheck) {
      vlog_node_t p = vlog_param(v, 0);
      assert(vlog_kind(p) == V_STRENGTH);
      strength = vlog_subkind(p);
   }

   vlog_lower_driver(g, target);

   const bool path_delay = vlog_has_path_delay(target);

   vlog_select_t to, from;
   if (!has_delay && !path_delay
       && (strength == 0 || (STRENGTH0(strength) != V_STRENGTH_HIGHZ
                             && STRENGTH1(strength) != V_STRENGTH_HIGHZ))
       && vlog_get_static_nets(g, target, &to)
       && vlog_get_static_nets(g, vlog_value(v), &from)
       && (!vlog_is_twostate(g, target)
           || vlog_is_twostate(g, vlog_value(v)))
       && vlog_lower_copy_nets(g, &to, &from, strength, TRANSFER_COPY)) {
      mir_build_return(g->mu, MIR_NULL_VALUE);

      mir_set_cursor(g->mu, start_bb, MIR_APPEND);
      mir_build_wait(g->mu, start_bb);
      return;
   }

   vlog_lower_sensitivity(g, vlog_value(v));

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   if (has_delay || path_delay)
      start_bb = vlog_lower_initial_driver(g, target, strength);

   mir_type_t type;
   unsigned nlvalues = 1, targetsz = 0;
   vlog_select_t lvalue1, *lvalues = &lvalue1;
   vlog_node_t *nodes LOCAL = NULL;
   if (vlog_kind(target) == V_CONCAT) {
      nlvalues = vlog_count_lvalues(target);
      lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));
      nodes = xmalloc_array(nlvalues, sizeof(vlog_node_t));

      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, nodes, &index);
      assert(index == nlvalues);

      for (int i = 0; i < nlvalues; i++)
         targetsz += lvalues[i].size;

      type = mir_vec4_type(g->mu, targetsz, false);
   }
   else {
      lvalue1 = vlog_lower_select(g, target);
      targetsz = lvalue1.size;
      type = vlog_target_type(g, target, &lvalue1);
   }

   vlog_node_t rhs = vlog_value(v);
   vlog_check_array_size(target, rhs);
   mir_type_t context = vlog_assign_context(g, type, rhs);
   mir_value_t value = vlog_lower_with_context(g, rhs, context);
   mir_value_t resize = vlog_lower_assign_cast(g, target, type, value);

   mir_value_t tmp = MIR_NULL_VALUE;
   if (targetsz != 1) {
      mir_type_t t_elem = mir_logic_type(g->mu);
      mir_type_t t_array = mir_carray_type(g->mu, targetsz, t_elem);
      tmp = vlog_get_temp(g, t_array);
   }

   mir_type_t t_offset = mir_offset_type(g->mu);

   mir_value_t unpacked = resize;
   if (nlvalues == 1)
      unpacked = vlog_stored_value(g, &lvalues[0], unpacked);
   if (mir_is_vector(g->mu, unpacked))
      unpacked = mir_build_unpack(g->mu, unpacked, strength, tmp);

   mir_value_t after = MIR_NULL_VALUE;
   if (sdf)
      after = vlog_lower_delayed_signal(g, v);
   else if (has_delay)
      after = vlog_lower_delay3(g, vlog_delay(v), resize);

   // Short pulses also reach the delayed signal of a timing check
   mir_value_t reject = after;
   if (tcheck)
      reject = mir_const(g->mu, mir_time_type(g->mu), 0);

   for (int i = 0, offset = 0; i < nlvalues; offset += lvalues[i].size, i++) {
      mir_value_t nets = mir_build_array_ref(g->mu, lvalues[i].obj,
                                             lvalues[i].dst_offset);

      mir_value_t src = unpacked;
      if (offset > 0 || !mir_is_null(lvalues[i].src_offset)) {
         mir_value_t pos =
            mir_build_add(g->mu, t_offset, mir_const(g->mu, t_offset, offset),
                          lvalues[i].src_offset);
         src = vlog_element_ref(g, unpacked, pos);
      }

      if (path_delay
          && vlog_lower_path_drive(g, nodes ? nodes[i] : target, &(lvalues[i]),
                                   src, after))
         ;
      else if (mir_is_null(after))
         mir_build_put_driver(g->mu, nets, lvalues[i].count, src);
      else
         mir_build_sched_waveform(g->mu, nets, lvalues[i].count, src, reject,
                                  after);
   }

   mir_build_wait(g->mu, start_bb);

   if (lvalues != &lvalue1)
      free(lvalues);
}

static void vlog_lower_net_process(vlog_gen_t *g, vlog_node_t v)
{
   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   int hops;
   mir_value_t var = mir_search_object(g->mu, v, &hops);
   assert(!mir_is_null(var));
   assert(hops > 0);

   const type_info_t *ti = vlog_decl_info(g, v);
   const unsigned total_size = ti->size * vlog_total_elements(v);

   mir_type_t t_offset = mir_offset_type(g->mu);

   {
      mir_value_t upref = mir_build_var_upref(g->mu, hops, var.id);
      mir_value_t nets = mir_build_load(g->mu, upref);
      mir_value_t count = mir_const(g->mu, t_offset, total_size);
      mir_build_drive_signal(g->mu, nets, count);

      vlog_lower_sensitivity(g, vlog_value(v));

      mir_build_return(g->mu, MIR_NULL_VALUE);
   }

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   {
      mir_value_t resize =
         vlog_lower_initial_value(g, v, vlog_value(v), ti);

      mir_value_t tmp = MIR_NULL_VALUE;
      if (total_size != 1) {
         mir_type_t t_elem = mir_logic_type(g->mu);
         mir_type_t t_array = mir_carray_type(g->mu, total_size, t_elem);
         tmp = vlog_get_temp(g, t_array);
      }

      mir_value_t upref = mir_build_var_upref(g->mu, hops, var.id);
      mir_value_t nets = mir_build_load(g->mu, upref);
      mir_value_t count = mir_const(g->mu, t_offset, total_size);

      mir_value_t unpacked = mir_build_unpack(g->mu, resize, ST_STRONG, tmp);
      mir_build_put_driver(g->mu, nets, count, unpacked);

      mir_build_wait(g->mu, start_bb);
   }
}

static mir_value_t vlog_lower_gate_input(vlog_gen_t *g, vlog_node_t v,
                                         mir_value_t value, int ninst, int bit)
{
   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);

   if (ninst > 1) {
      // In an array of instances a terminal as wide as the array
      // connects one bit to each instance
      mir_type_t type = mir_get_type(g->mu, value);
      const int width = mir_get_size(g->mu, type);
      if (width == ninst) {
         if (mir_get_class(g->mu, type) != MIR_TYPE_VEC4)
            value = mir_build_cast(g->mu, mir_vec4_type(g->mu, width, false),
                                   value);

         mir_type_t t_offset = mir_offset_type(g->mu);
         mir_value_t pos = mir_const(g->mu, t_offset, bit);
         return mir_build_extract(g->mu, t_logic, value, pos);
      }
      else if (width != 1)
         fatal_at(vlog_loc(v), "terminal width %d does not match %d "
                  "instances in array of gates %pQ", width, ninst,
                  vlog_ident(v));
   }

   return vlog_lower_cast(g, t_logic, value);
}

static uint8_t vlog_switch_output(vlog_gate_kind_t kind, vlog_logic_t control,
                                  uint8_t net)
{
   // Truth table of the MOS switches in 1800-2023 section 28.7 and the
   // reduction of the strength in sections 28.13 and 28.14

   const bool active_high = kind == V_GATE_NMOS || kind == V_GATE_RNMOS;
   const bool resistive = kind == V_GATE_RNMOS || kind == V_GATE_RPMOS;

   static const vlog_strength_t reduce[2][8] = {
      { V_STRENGTH_HIGHZ, V_STRENGTH_SMALL, V_STRENGTH_MEDIUM,
        V_STRENGTH_WEAK, V_STRENGTH_LARGE, V_STRENGTH_PULL,
        V_STRENGTH_STRONG, V_STRENGTH_STRONG },
      { V_STRENGTH_HIGHZ, V_STRENGTH_SMALL, V_STRENGTH_SMALL,
        V_STRENGTH_MEDIUM, V_STRENGTH_MEDIUM, V_STRENGTH_WEAK,
        V_STRENGTH_PULL, V_STRENGTH_PULL },
   };

   const vlog_logic_t data = net & 3;
   const vlog_strength_t s0 = reduce[resistive][STRENGTH0(net)];
   const vlog_strength_t s1 = reduce[resistive][STRENGTH1(net)];

   if (data == LOGIC_Z || control == (active_high ? LOGIC_0 : LOGIC_1))
      return LOGIC_Z;
   else if (control == (active_high ? LOGIC_1 : LOGIC_0))
      return data | MAKE_STRENGTH(s0, s1);
   else {
      // The output is either the input or not driven, which is shown as L
      // or H in the truth table
      return LOGIC_X | MAKE_STRENGTH(data == LOGIC_1 ? 0 : s0,
                                     data == LOGIC_0 ? 0 : s1);
   }
}

static uint8_t vlog_tristate_output(vlog_gate_kind_t kind, uint8_t strength,
                                    vlog_logic_t control, vlog_logic_t data)
{
   // Truth table of the three-state gates in 1800-2023 section 28.6

   const bool active_high = kind == V_GATE_BUFIF1 || kind == V_GATE_NOTIF1;
   const bool negate = kind == V_GATE_NOTIF0 || kind == V_GATE_NOTIF1;

   if (data == LOGIC_Z)
      data = LOGIC_X;
   else if (negate && data != LOGIC_X)
      data = (data == LOGIC_0) ? LOGIC_1 : LOGIC_0;

   if (control == (active_high ? LOGIC_0 : LOGIC_1))
      return LOGIC_Z;
   else if (control == (active_high ? LOGIC_1 : LOGIC_0))
      return data | strength;
   else {
      // Either the value or not driven which is shown as L or H
      return LOGIC_X
         | MAKE_STRENGTH(data == LOGIC_1 ? 0 : STRENGTH0(strength),
                         data == LOGIC_0 ? 0 : STRENGTH1(strength));
   }
}

static mir_value_t vlog_lower_tristate_strength(vlog_gen_t *g, vlog_node_t v,
                                                mir_value_t data,
                                                mir_value_t control,
                                                uint8_t strength, int ninst,
                                                mir_value_t unpacked)
{
   // Replace the output of the gates with values which have the strength
   // of an unknown control input

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_uint8 = mir_int_type(g->mu, 0, UINT8_MAX);
   mir_type_t t_table = mir_carray_type(g->mu, 16, t_uint8);

   mir_value_t entries[16];
   for (int i = 0; i < 16; i++)
      entries[i] = mir_const(g->mu, t_uint8,
                             vlog_tristate_output(vlog_subkind(v), strength,
                                                  i >> 2, i & 3));

   mir_value_t table =
      mir_build_address_of(g->mu, mir_const_array(g->mu, t_table, entries,
                                                  16));
   mir_value_t stride = mir_const(g->mu, t_offset, 4);

   for (int bit = 0; bit < ninst; bit++) {
      mir_value_t en = vlog_lower_gate_input(g, v, control, ninst, bit);
      mir_value_t in = vlog_lower_gate_input(g, v, data, ninst, bit);
      mir_value_t args[] = {
         mir_build_unpack(g->mu, en, 0, MIR_NULL_VALUE),
         mir_build_unpack(g->mu, in, 0, MIR_NULL_VALUE),
      };
      mir_value_t ptr = mir_build_table_ref(g->mu, table, stride, args, 2);
      mir_value_t byte = mir_build_load(g->mu, ptr);

      if (ninst == 1)
         return byte;

      mir_value_t pos = mir_const(g->mu, t_offset, bit);
      mir_build_store(g->mu, vlog_element_ref(g, unpacked, pos), byte);
   }

   return unpacked;
}

static void vlog_lower_mos_switch(vlog_gen_t *g, vlog_node_t v)
{
   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   assert(vlog_params(v) == 3);
   vlog_node_t target = vlog_target(v);
   vlog_node_t data = vlog_param(v, 1), control = vlog_param(v, 2);

   vlog_lower_driver(g, target);
   vlog_lower_sensitivity(g, data);
   vlog_lower_sensitivity(g, control);

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   const bool path_delay = vlog_has_path_delay(target);

   if (vlog_has_delay(v) || path_delay)
      start_bb = vlog_lower_initial_driver(g, target, ST_STRONG);

   int ninst = 1;
   if (vlog_ranges(v) > 0)
      ninst = vlog_size(vlog_range(v, 0));

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_uint8 = mir_int_type(g->mu, 0, UINT8_MAX);
   mir_type_t t_vec1 = mir_vec4_type(g->mu, 1, false);
   mir_type_t t_out = mir_carray_type(g->mu, ninst, t_uint8);
   mir_type_t t_table = mir_carray_type(g->mu, 1024, t_uint8);

   mir_value_t *entries LOCAL = xmalloc_array(1024, sizeof(mir_value_t));
   for (int i = 0; i < 1024; i++)
      entries[i] = mir_const(g->mu, t_uint8,
                             vlog_switch_output(vlog_subkind(v), i >> 8, i));

   mir_value_t table =
      mir_build_address_of(g->mu, mir_const_array(g->mu, t_table, entries,
                                                  1024));
   mir_value_t stride = mir_const(g->mu, t_offset, 256);

   // The strength of a net is passed to the output
   mir_value_t nets = MIR_NULL_VALUE, value = MIR_NULL_VALUE;
   unsigned width = 0;
   if (vlog_is_net(data) && vlog_kind(data) != V_CONCAT) {
      vlog_select_t s = vlog_lower_select(g, data);
      int64_t count;
      if (mir_get_const(g->mu, s.count, &count) && count == s.size) {
         width = s.size;
         nets = mir_build_resolved(g->mu, mir_build_array_ref(g->mu, s.obj,
                                                              s.dst_offset));
      }
   }

   if (mir_is_null(nets))
      value = vlog_lower_rvalue(g, data);
   else if (ninst == 1 && width > 1) {
      nets = mir_build_array_ref(g->mu, nets,
                                 mir_const(g->mu, t_offset, width - 1));
      width = 1;
   }
   else if (width != 1 && width != ninst)
      fatal_at(vlog_loc(v), "terminal width %d does not match %d "
               "instances in array of gates %pQ", width, ninst,
               vlog_ident(v));

   mir_value_t enable = vlog_lower_rvalue(g, control);
   mir_value_t out = vlog_get_temp(g, t_out);

   for (int bit = 0; bit < ninst; bit++) {
      mir_value_t pos = mir_const(g->mu, t_offset, bit), byte;
      if (mir_is_null(nets)) {
         mir_value_t in = vlog_lower_gate_input(g, v, value, ninst, bit);
         byte = mir_build_unpack(g->mu, in, ST_STRONG, MIR_NULL_VALUE);
      }
      else
         byte = mir_build_load(g->mu, width == 1 ? nets
                               : mir_build_array_ref(g->mu, nets, pos));

      mir_value_t en = vlog_lower_gate_input(g, v, enable, ninst, bit);
      mir_value_t args[] = {
         mir_build_unpack(g->mu, en, 0, MIR_NULL_VALUE), byte
      };
      mir_value_t ptr = mir_build_table_ref(g->mu, table, stride, args, 2);
      mir_build_store(g->mu, mir_build_array_ref(g->mu, out, pos),
                      mir_build_load(g->mu, ptr));
   }

   vlog_select_t lvalue = vlog_lower_select(g, target);

   if (lvalue.size != ninst)
      fatal_at(vlog_loc(v), "output terminal width %d does not match %d "
               "instance%s of switch %pQ", lvalue.size, ninst,
               ninst > 1 ? "s" : "", vlog_ident(v));

   mir_value_t dst = mir_build_array_ref(g->mu, lvalue.obj, lvalue.dst_offset);
   mir_value_t src = mir_build_array_ref(g->mu, out,
                                         mir_const(g->mu, t_offset, 0));

   if (path_delay && !vlog_has_delay(v)
       && vlog_lower_path_drive(g, target, &lvalue, src, MIR_NULL_VALUE))
      ;
   else if (!vlog_has_delay(v))
      mir_build_put_driver(g->mu, dst, lvalue.count, src);
   else {
      mir_value_t one = mir_const(g->mu, t_offset, 1);
      for (int bit = 0; bit < ninst; bit++) {
         mir_value_t pos = mir_const(g->mu, t_offset, bit);
         mir_value_t ptr = mir_build_array_ref(g->mu, src, pos);
         mir_value_t byte = mir_build_load(g->mu, ptr);
         mir_value_t packed = mir_build_pack(g->mu, t_vec1, byte);
         mir_value_t after = vlog_lower_delay3(g, vlog_delay(v), packed);
         mir_build_sched_waveform(g->mu, mir_build_array_ref(g->mu, dst, pos),
                                  one, ptr, after, after);
      }
   }

   mir_build_wait(g->mu, start_bb);
}

static void vlog_lower_pass_switch(vlog_gen_t *g, vlog_node_t v)
{
   // The model resolves the nets on both sides of the bidirectional
   // switches together so this process only evaluates the control input

   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   const vlog_gate_kind_t kind = vlog_subkind(v);
   const bool resistive = kind == V_GATE_RTRAN || kind == V_GATE_RTRANIF0
      || kind == V_GATE_RTRANIF1;
   const bool active_low = kind == V_GATE_TRANIF0 || kind == V_GATE_RTRANIF0;

   vlog_node_t control = vlog_params(v) > 1 ? vlog_param(v, 1) : NULL;
   if (control != NULL)
      vlog_lower_sensitivity(g, control);

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   int ninst = 1;
   if (vlog_ranges(v) > 0)
      ninst = vlog_size(vlog_range(v, 0));

   vlog_select_t ends[2];
   vlog_node_t terms[2] = { vlog_target(v), vlog_param(v, 0) };
   for (int i = 0; i < 2; i++) {
      if (vlog_kind(terms[i]) == V_CONCAT)
         fatal_at(vlog_loc(terms[i]), "sorry, a concatenation cannot be "
                  "connected to a bidirectional switch");

      ends[i] = vlog_lower_select(g, terms[i]);

      if (ends[i].size != 1 && ends[i].size != ninst)
         fatal_at(vlog_loc(terms[i]), "terminal width %d does not match %d "
                  "instance%s of switch %pQ", ends[i].size, ninst,
                  ninst > 1 ? "s" : "", vlog_ident(v));

      int64_t count;
      if (!mir_get_const(g->mu, ends[i].count, &count)
          || count != ends[i].size)
         fatal_at(vlog_loc(terms[i]), "the terminal of a bidirectional switch "
                  "must have a constant index in the range of the net");
   }

   mir_value_t enable = MIR_NULL_VALUE;
   if (control != NULL)
      enable = vlog_lower_rvalue(g, control);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_time = mir_time_type(g->mu);
   mir_value_t one = mir_const(g->mu, t_offset, 1);

   const int flags = resistive ? 4 : 0;
   mir_value_t open = mir_const(g->mu, t_time, SWITCH_OPEN | flags);
   mir_value_t closed = mir_const(g->mu, t_time, SWITCH_CLOSED | flags);
   mir_value_t unknown = mir_const(g->mu, t_time, SWITCH_UNKNOWN | flags);

   for (int bit = 0; bit < ninst; bit++) {
      mir_value_t state = closed;
      if (control != NULL) {
         mir_value_t en = vlog_lower_gate_input(g, v, enable, ninst, bit);
         mir_value_t tests[4];
         vlog_lower_logic_tests(g, mir_build_unpack(g->mu, en, 0,
                                                    MIR_NULL_VALUE), tests);
         state = mir_build_select(g->mu, t_time, tests[active_low], open,
                                  unknown);
         state = mir_build_select(g->mu, t_time, tests[!active_low], closed,
                                  state);
      }

      mir_value_t nets[2];
      for (int i = 0; i < 2; i++) {
         mir_value_t offset = ends[i].dst_offset;
         if (ends[i].size > 1)
            offset = mir_build_add(g->mu, t_offset, offset,
                                   mir_const(g->mu, t_offset, bit));
         nets[i] = mir_build_array_ref(g->mu, ends[i].obj, offset);
      }

      mir_build_transfer_signal(g->mu, nets[0], nets[1], one, state,
                                mir_const(g->mu, t_time, TRANSFER_SWITCH));
   }

   mir_build_wait(g->mu, start_bb);
}

static void vlog_lower_gate_inst(vlog_gen_t *g, vlog_node_t v)
{
   switch (vlog_subkind(v)) {
   case V_GATE_TRAN:
   case V_GATE_RTRAN:
   case V_GATE_TRANIF0:
   case V_GATE_TRANIF1:
   case V_GATE_RTRANIF0:
   case V_GATE_RTRANIF1:
      vlog_lower_pass_switch(g, v);
      return;
   case V_GATE_NMOS:
   case V_GATE_PMOS:
   case V_GATE_RNMOS:
   case V_GATE_RPMOS:
      vlog_lower_mos_switch(g, v);
      return;
   default:
      break;
   }

   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   vlog_lower_driver(g, vlog_target(v));

   mir_type_t t_logic = mir_vec4_type(g->mu, 1, false);

   const int nparams = vlog_params(v);
   int first_term = 0;
   uint8_t strength = ST_STRONG;
   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      if (vlog_kind(p) == V_STRENGTH) {
         first_term = i + 1;
         strength = vlog_subkind(p);
      }
      else
         vlog_lower_sensitivity(g, p);
   }

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   const bool path_delay = vlog_has_path_delay(vlog_target(v));

   if (vlog_has_delay(v) || path_delay)
      start_bb = vlog_lower_initial_driver(g, vlog_target(v), strength);

   mir_value_t *inputs LOCAL = xmalloc_array(nparams, sizeof(mir_value_t));
   for (int i = first_term; i < nparams; i++)
      inputs[i] = vlog_lower_rvalue(g, vlog_param(v, i));

   int ninst = 1;
   if (vlog_ranges(v) > 0)
      ninst = vlog_size(vlog_range(v, 0));

   mir_type_t t_vec = mir_vec4_type(g->mu, ninst, false);
   mir_type_t t_offset = mir_offset_type(g->mu);

   mir_value_t result = MIR_NULL_VALUE;
   if (ninst > 1) {
      mir_value_t zero = mir_const_vec(g->mu, t_logic, 0, 0);
      result = mir_build_cast(g->mu, t_vec, zero);
   }

   for (int bit = 0; bit < ninst; bit++) {
      bool negate = false;
      mir_value_t value = MIR_NULL_VALUE;
      const vlog_gate_kind_t kind = vlog_subkind(v);
      switch (kind) {
      case V_GATE_PULLUP:
      case V_GATE_PULLDOWN:
         value = mir_const_vec(g->mu, t_logic, kind == V_GATE_PULLUP, 0);
         break;

      case V_GATE_NAND:
      case V_GATE_NOR:
      case V_GATE_XNOR:
         negate = true;
      case V_GATE_AND:
      case V_GATE_OR:
      case V_GATE_XOR:
         {
            static const mir_vec_op_t op_map[] = {
               [V_GATE_AND] = MIR_VEC_BIT_AND,
               [V_GATE_NAND] = MIR_VEC_BIT_AND,
               [V_GATE_OR] = MIR_VEC_BIT_OR,
               [V_GATE_NOR] = MIR_VEC_BIT_OR,
               [V_GATE_XOR] = MIR_VEC_BIT_XOR,
               [V_GATE_XNOR] = MIR_VEC_BIT_XOR,
            };

            value = vlog_lower_gate_input(g, v, inputs[first_term],
                                          ninst, bit);

            const int nelems = nparams - first_term;
            for (int i = 1; i < nelems; i++) {
               mir_value_t cast =
                  vlog_lower_gate_input(g, v, inputs[first_term + i],
                                        ninst, bit);
               value = mir_build_binary(g->mu, op_map[kind], t_logic,
                                        value, cast);
            }

            if (negate)
               value = mir_build_unary(g->mu, MIR_VEC_BIT_NOT, t_logic,
                                       value);
         }
         break;

      case V_GATE_NOT:
         {
            mir_value_t cast = vlog_lower_gate_input(g, v, inputs[nparams - 1],
                                                     ninst, bit);
            value = mir_build_unary(g->mu, MIR_VEC_BIT_NOT, t_logic, cast);
         }
         break;

      case V_GATE_BUF:
         {
            // Invert twice for correct X/Z behaviour
            mir_value_t cast = vlog_lower_gate_input(g, v, inputs[nparams - 1],
                                                     ninst, bit);
            value = mir_build_unary(g->mu, MIR_VEC_BIT_NOT, t_logic, cast);
            value = mir_build_unary(g->mu, MIR_VEC_BIT_NOT, t_logic, value);
         }
         break;

      case V_GATE_NOTIF0:
      case V_GATE_NOTIF1:
         negate = true;
         // Fall-through
      case V_GATE_BUFIF0:
      case V_GATE_BUFIF1:
         {
            mir_value_t cast = vlog_lower_gate_input(g, v, inputs[first_term],
                                                     ninst, bit);

            // The first inversion also changes Z to X
            cast = mir_build_unary(g->mu, MIR_VEC_BIT_NOT, t_logic, cast);
            if (!negate)
               cast = mir_build_unary(g->mu, MIR_VEC_BIT_NOT, t_logic, cast);

            mir_value_t enable_cast =
               vlog_lower_gate_input(g, v, inputs[first_term + 1],
                                     ninst, bit);

            const bool active_high =
               kind == V_GATE_BUFIF1 || kind == V_GATE_NOTIF1;
            mir_value_t active_value =
               mir_const_vec(g->mu, t_logic, active_high, 0);
            mir_value_t active_vec =
               mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_logic, enable_cast,
                                active_value);
            mir_value_t active = vlog_lower_test(g, active_vec);
            mir_value_t inactive_value =
               mir_const_vec(g->mu, t_logic, !active_high, 0);
            mir_value_t inactive_vec =
               mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_logic, enable_cast,
                                inactive_value);
            mir_value_t inactive = vlog_lower_test(g, inactive_vec);
            mir_value_t highz = mir_const_vec(g->mu, t_logic, 0, 1);
            mir_value_t unknown = mir_const_vec(g->mu, t_logic, 1, 1);

            // Unknown when the control is X or Z, see 1800-2023 section 28.6
            mir_value_t other =
               mir_build_select(g->mu, t_logic, inactive, highz, unknown);

            value = mir_build_select(g->mu, t_logic, active, cast, other);
         }
         break;

      default:
         CANNOT_HANDLE(v);
      }

      if (ninst == 1)
         result = value;
      else
         result = mir_build_insert(g->mu, value, result,
                                   mir_const(g->mu, t_offset, bit));
   }

   vlog_node_t target = vlog_target(v);
   unsigned nlvalues = 1, targetsz = 0;
   vlog_select_t *lvalues LOCAL = NULL, lvalue;
   if (vlog_kind(target) == V_CONCAT) {
      nlvalues = vlog_count_lvalues(target);
      lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));

      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, NULL, &index);
      assert(index == nlvalues);

      for (int i = 0; i < nlvalues; i++)
         targetsz += lvalues[i].size;

      lvalue = lvalues[0];
   }
   else {
      lvalue = vlog_lower_select(g, target);
      targetsz = lvalue.size;
   }

   if ((ninst > 1 || nlvalues > 1) && targetsz != ninst)
      fatal_at(vlog_loc(v), "output terminal width %d does not match %d "
               "instances in array of gates %pQ", targetsz, ninst,
               vlog_ident(v));
   else if (nlvalues > 1 && (vlog_has_delay(v) || path_delay))
      fatal_at(vlog_loc(v), "sorry, an array of gates with a delay cannot "
               "drive a concatenation");

   mir_value_t tmp = MIR_NULL_VALUE;
   if (ninst > 1) {
      mir_type_t t_elem = mir_logic_type(g->mu);
      mir_type_t t_array = mir_carray_type(g->mu, ninst, t_elem);
      tmp = vlog_get_temp(g, t_array);
   }

   mir_value_t unpacked = mir_build_unpack(g->mu, result, strength, tmp);

   switch (vlog_subkind(v)) {
   case V_GATE_BUFIF0:
   case V_GATE_BUFIF1:
   case V_GATE_NOTIF0:
   case V_GATE_NOTIF1:
      unpacked = vlog_lower_tristate_strength(g, v, inputs[first_term],
                                              inputs[first_term + 1],
                                              strength, ninst, unpacked);
      break;
   default:
      break;
   }

   if (nlvalues > 1) {
      unsigned offset = 0;
      for (int i = 0; i < nlvalues; i++) {
         mir_value_t pos = mir_const(g->mu, t_offset, offset);
         mir_value_t part = mir_build_array_ref(g->mu, lvalues[i].obj,
                                                lvalues[i].dst_offset);
         mir_build_put_driver(g->mu, part, lvalues[i].count,
                              vlog_element_ref(g, unpacked, pos));
         offset += lvalues[i].size;
      }

      mir_build_wait(g->mu, start_bb);
      return;
   }

   mir_value_t nets =
      mir_build_array_ref(g->mu, lvalue.obj, lvalue.dst_offset);

   if (path_delay && (ninst == 1 || !vlog_has_delay(v))
       && vlog_lower_path_drive(g, vlog_target(v), &lvalue, unpacked,
                                vlog_has_delay(v)
                                ? vlog_lower_delay3(g, vlog_delay(v), result)
                                : MIR_NULL_VALUE))
      ;
   else if (!vlog_has_delay(v))
      mir_build_put_driver(g->mu, nets, lvalue.count, unpacked);
   else if (ninst == 1) {
      mir_value_t after = vlog_lower_delay3(g, vlog_delay(v), result);
      mir_build_sched_waveform(g->mu, nets, lvalue.count, unpacked, after,
                               after);
   }
   else {
      // Each gate has its own delay and pulse rejection
      mir_value_t one = mir_const(g->mu, t_offset, 1);
      for (int bit = 0; bit < ninst; bit++) {
         mir_value_t pos = mir_const(g->mu, t_offset, bit);
         mir_value_t value = mir_build_extract(g->mu, t_logic, result, pos);
         mir_value_t after = vlog_lower_delay3(g, vlog_delay(v), value);
         mir_build_sched_waveform(g->mu, mir_build_array_ref(g->mu, nets, pos),
                                  one, vlog_element_ref(g, unpacked, pos),
                                  after, after);
      }
   }

   mir_build_wait(g->mu, start_bb);
}

static bool vlog_is_pulled_net(vlog_node_t v)
{
   // A tri0 or tri1 net has a driver added by vlog_simp
   if (vlog_kind(v) != V_NET_DECL)
      return false;

   const vlog_net_kind_t kind = vlog_subkind(v);
   return kind == V_NET_TRI0 || kind == V_NET_TRI1;
}

static void vlog_lower_inout_map(vlog_gen_t *g, vlog_node_t v)
{
   // An inout port connected to a concatenation or to a net with another
   // width is joined to each of the nets with a non-resistive transistor,
   // see 1800-2023 section 23.3.3

   vlog_node_t port = vlog_ref(v), target = vlog_value(v);

   const type_info_t *ti = vlog_decl_info(g, vlog_ref(port));
   const int width = ti->size * vlog_total_elements(port);

   mir_value_t signal = mir_add_param(g->mu, ti->signal, MIR_NULL_STAMP,
                                      vlog_ident(port));

   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   mir_build_return(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   const unsigned nlvalues =
      vlog_kind(target) == V_CONCAT ? vlog_count_lvalues(target) : 1;
   vlog_select_t *lvalues LOCAL =
      xmalloc_array(nlvalues, sizeof(vlog_select_t));

   if (vlog_kind(target) == V_CONCAT) {
      unsigned index = 0;
      vlog_lower_lvalues(g, target, lvalues, NULL, &index);
      assert(index == nlvalues);
   }
   else
      lvalues[0] = vlog_lower_select(g, target);

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_time = mir_time_type(g->mu);
   mir_value_t one = mir_const(g->mu, t_offset, 1);
   mir_value_t closed = mir_const(g->mu, t_time, SWITCH_CLOSED);
   mir_value_t kind = mir_const(g->mu, t_time, TRANSFER_SWITCH);

   // Start from the least significant bit
   int pos = width;
   for (int i = nlvalues - 1; i >= 0; i--) {
      const vlog_select_t *lv = &(lvalues[i]);

      int64_t count, first;
      if (!mir_get_const(g->mu, lv->count, &count)
          || !mir_get_const(g->mu, lv->src_offset, &first))
         fatal_at(vlog_loc(target), "the net connected to inout port %pQ "
                  "must be selected with a constant index", vlog_ident(port));

      for (int bit = lv->size - 1; bit >= 0 && pos > 0; bit--) {
         pos--;

         if (bit < first || bit >= first + count)
            continue;   // Outside the range of the net

         mir_value_t offset =
            mir_build_add(g->mu, t_offset, lv->dst_offset,
                          mir_const(g->mu, t_offset, bit - first));
         mir_value_t outer = mir_build_array_ref(g->mu, lv->obj, offset);
         mir_value_t inner =
            mir_build_array_ref(g->mu, signal, mir_const(g->mu, t_offset, pos));

         mir_build_transfer_signal(g->mu, inner, outer, one, closed, kind);
      }
   }

   mir_build_wait(g->mu, start_bb);
}

static void vlog_lower_port_map(vlog_gen_t *g, vlog_node_t v)
{
   vlog_node_t port = vlog_ref(v);
   assert(vlog_kind(port) == V_PORT_DECL);

   v_port_kind_t kind = vlog_subkind(port);
   if (kind == V_PORT_INOUT && !vlog_is_net(vlog_value(v)))
      kind = V_PORT_INPUT;   // Declared without a direction

   if (kind == V_PORT_INOUT) {
      vlog_lower_inout_map(g, v);
      return;
   }

   const type_info_t *ti = vlog_decl_info(g, vlog_ref(port));
   const unsigned nelems = vlog_total_elements(port);
   const unsigned total_size = ti->size * nelems;
   mir_value_t signal = mir_add_param(g->mu, ti->signal, MIR_NULL_STAMP,
                                      vlog_ident(port));

   mir_type_t t_offset = mir_offset_type(g->mu);

   mir_block_t start_bb = mir_add_block(g->mu);
   assert(start_bb.id == 1);

   // The value is copied by the kernel if there is no conversion
   bool copied = false;
   const bool path_delay = kind == V_PORT_OUTPUT
      && vlog_has_path_delay(vlog_value(v));
   const bool can_copy = !vlog_has_delay(v) && !path_delay
      && !vlog_is_array(port)
      && !vlog_is_real(port);

   mir_type_t t_port = ti->type;
   if (can_copy)
      t_port = vlog_object_type(g, ti, nelems);

   vlog_select_t whole = {
      .obj        = signal,
      .size       = total_size,
      .dst_offset = mir_const(g->mu, t_offset, 0),
      .count      = mir_const(g->mu, t_offset, total_size),
      .src_offset = mir_const(g->mu, t_offset, 0),
      .type       = t_port,
   }, other;

   {
      switch (kind) {
      case V_PORT_INPUT:
         {
            mir_value_t count = mir_const(g->mu, t_offset, total_size);
            mir_build_drive_signal(g->mu, signal, count);

            uint8_t strength = vlog_is_net(port) ? ST_STRONG : 0;
            int kind = TRANSFER_COPY;
            if (vlog_is_sdf_port(port)) {
               kind = TRANSFER_INPUT;
               if (vlog_is_net(vlog_value(v)))
                  strength = 0;   // Same strength as the net
            }

            copied = can_copy
               && vlog_get_static_nets(g, vlog_value(v), &other)
               && (!ti->twostate || vlog_is_twostate(g, vlog_value(v)))
               && vlog_lower_copy_nets(g, &whole, &other,
                                       strength, kind);

            if (!copied && kind == TRANSFER_INPUT && can_copy)
               copied = vlog_lower_copy_concat(g, &whole, vlog_value(v));

            if (!copied)
               vlog_lower_sensitivity(g, vlog_value(v));
         }
         break;
      case V_PORT_OUTPUT:
         {
            vlog_lower_driver(g, vlog_value(v));

            copied = can_copy
               && vlog_get_static_nets(g, vlog_value(v), &other)
               && (ti->twostate || !vlog_is_twostate(g, vlog_value(v)))
               && vlog_lower_copy_nets(g, &other, &whole,
                                       vlog_is_sdf_port(port) ? 0
                                       : vlog_target_strength(vlog_value(v)),
                                       vlog_is_sdf_port(port)
                                       ? TRANSFER_OUTPUT : TRANSFER_COPY);
            if (copied)
               break;

            mir_value_t count = mir_const(g->mu, t_offset, total_size);
            mir_build_sched_event(g->mu, signal, count);
         }
         break;
      default:
         should_not_reach_here();
      }

      mir_build_return(g->mu, MIR_NULL_VALUE);
   }

   mir_set_cursor(g->mu, start_bb, MIR_APPEND);

   if (copied) {
      mir_build_wait(g->mu, start_bb);
      return;
   }

   if (vlog_has_delay(v) || path_delay)
      start_bb = vlog_lower_initial_driver(g, vlog_value(v), ST_STRONG);

   unsigned nlvalues = 1, targetsz = 0;
   vlog_select_t lvalue1, *lvalues = &lvalue1;
   vlog_node_t *nodes LOCAL = NULL;
   mir_value_t resize;
   uint8_t strength;

   switch(kind) {
   case V_PORT_OUTPUT:
      {
         vlog_node_t target = vlog_value(v);
         strength = vlog_target_strength(target);

         if (vlog_kind(target) == V_CONCAT) {
            nlvalues = vlog_count_lvalues(target);
            lvalues = xmalloc_array(nlvalues, sizeof(vlog_select_t));
            nodes = xmalloc_array(nlvalues, sizeof(vlog_node_t));

            unsigned index = 0;
            vlog_lower_lvalues(g, target, lvalues, nodes, &index);
            assert(index == nlvalues);

            for (int i = 0; i < nlvalues; i++)
               targetsz += lvalues[i].size;
         }
         else {
            lvalue1 = vlog_lower_select(g, target);
            targetsz = lvalue1.size;
         }

         mir_type_t t_vec;
         if (lvalues == &lvalue1)
            t_vec = vlog_target_type(g, target, &lvalue1);
         else
            t_vec = mir_vec4_type(g->mu, targetsz, false);

         mir_value_t resolved = mir_build_resolved(g->mu, signal);

         mir_value_t value;
         if (mir_get_class(g->mu, ti->type) == MIR_TYPE_REAL)
            value = mir_build_load(g->mu, resolved);
         else
            value = mir_build_pack(g->mu, vlog_object_type(g, ti, nelems),
                                   resolved);

         resize = vlog_lower_assign_cast(g, target, t_vec, value);
      }
      break;

   case V_PORT_INPUT:
      {
         resize = vlog_lower_initial_value(g, port, vlog_value(v), ti);
         strength = vlog_is_net(port) ? ST_STRONG : 0;

         mir_value_t zero = mir_const(g->mu, t_offset, 0);

         targetsz = total_size;
         lvalue1 = (vlog_select_t){
            .obj        = signal,
            .size       = total_size,
            .dst_offset = zero,
            .count      = mir_const(g->mu, t_offset, total_size),
            .src_offset = zero,
            .type       = vlog_object_type(g, ti, nelems),
         };
      }
      break;

   default:
      should_not_reach_here();
   }

   mir_value_t tmp = MIR_NULL_VALUE;
   if (targetsz != 1) {
      mir_type_t t_array = mir_carray_type(g->mu, targetsz, ti->unpacked);
      tmp = vlog_get_temp(g, t_array);
   }

   mir_value_t unpacked = resize;
   if (nlvalues == 1)
      unpacked = vlog_stored_value(g, &lvalues[0], unpacked);
   if (mir_is_vector(g->mu, unpacked))
      unpacked = mir_build_unpack(g->mu, unpacked, strength, tmp);

   mir_value_t after = MIR_NULL_VALUE;
   if (vlog_has_delay(v))
      after = vlog_lower_delay3(g, vlog_delay(v), resize);

   for (int i = 0, offset = 0; i < nlvalues; offset += lvalues[i].size, i++) {
      mir_value_t nets = mir_build_array_ref(g->mu, lvalues[i].obj,
                                             lvalues[i].dst_offset);

      mir_value_t pos = mir_build_add(g->mu, t_offset,
                                      mir_const(g->mu, t_offset, offset),
                                      lvalues[i].src_offset);
      mir_value_t src = vlog_element_ref(g, unpacked, pos);

      if (path_delay
          && vlog_lower_path_drive(g, nodes ? nodes[i] : vlog_value(v),
                                   &(lvalues[i]), src, after))
         ;
      else if (mir_is_null(after))
         mir_build_put_driver(g->mu, nets, lvalues[i].count, src);
      else
         mir_build_sched_waveform(g->mu, nets, lvalues[i].count, src, after,
                                  after);
   }

   if (lvalues != &lvalue1)
      free(lvalues);

   mir_build_wait(g->mu, start_bb);
}

static mir_value_t vlog_lower_tcheck_event(vlog_gen_t *g, vlog_node_t v)
{
   assert (vlog_kind(v) == V_TCHECK_EVENT);

   vlog_node_t sig = vlog_param(v, 0);

   v_event_kind_t edge = V_EVENT_LEVEL;
   if (vlog_kind(sig) == V_EVENT) {
      edge = vlog_subkind(sig);
      sig = vlog_value(sig);
   }

   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_time = mir_time_type(g->mu);
   mir_value_t t_zero = mir_const(g->mu, t_time, 0);

   vlog_select_t lvalue = vlog_lower_select(g, sig);
   mir_value_t count = mir_const(g->mu, t_offset, lvalue.size);

   mir_value_t nets;
   if (!vlog_lower_event_nets(g, &lvalue, &nets))
      return mir_const(g->mu, mir_bool_type(g->mu), 0);   // Never changes

   mir_value_t last_event = mir_build_last_event(g->mu, nets, count);
   mir_value_t cond = mir_build_cmp(g->mu, MIR_CMP_EQ, last_event, t_zero);

   if ((edge == V_EVENT_POSEDGE || edge == V_EVENT_NEGEDGE)
       && lvalue.size == 1)
      cond = mir_build_and(g->mu, cond, vlog_lower_edge(g, nets, edge));

   if (vlog_params(v) > 1) {
      mir_value_t scond = vlog_lower_rvalue(g, vlog_param(v, 1));
      mir_value_t test = vlog_lower_test(g, scond);
      cond = mir_build_and(g->mu, cond, test);
   }

   return cond;
}

static void vlog_lower_notifier(vlog_gen_t *g, vlog_node_t v)
{
   // Toggle the notifier when a timing check reports a violation: see
   // 1800-2023 section 31.6

   vlog_select_t s = vlog_lower_select(g, v);
   mir_value_t nets = mir_build_array_ref(g->mu, s.obj, s.dst_offset);
   mir_value_t byte = mir_build_load(g->mu, mir_build_resolved(g->mu, nets));

   mir_value_t tests[4];
   vlog_lower_logic_tests(g, byte, tests);

   mir_type_t type = mir_get_type(g->mu, byte);
   mir_value_t zero = mir_const(g->mu, type, LOGIC_0);
   mir_value_t one = mir_const(g->mu, type, LOGIC_1);
   mir_value_t highz = mir_const(g->mu, type, LOGIC_Z);

   mir_value_t next =
      mir_build_select(g->mu, type, tests[0], one,
                       mir_build_select(g->mu, type, tests[2], highz, zero));

   mir_build_deposit_signal(g->mu, nets,
                            mir_const(g->mu, mir_offset_type(g->mu), 1), next);
}

static mir_value_t vlog_tcheck_limit(vlog_gen_t *g, mir_value_t value)
{
   // Bits that are X or Z count as zero
   mir_type_t type = mir_get_type(g->mu, value);
   if (mir_get_class(g->mu, type) == MIR_TYPE_VEC4) {
      mir_type_t t_vec2 = mir_vec2_type(g->mu, mir_get_size(g->mu, type),
                                        mir_get_signed(g->mu, type));
      value = mir_build_cast(g->mu, t_vec2, value);
   }

   return mir_build_cast(g->mu, mir_time_type(g->mu), value);
}

static void vlog_lower_tcheck(vlog_gen_t *g, vlog_node_t tcheck)
{
   vlog_tcheck_kind_t tkind = vlog_subkind(tcheck);

   switch (tkind) {
   case V_TCHECK_SETUP:
   case V_TCHECK_HOLD:
   case V_TCHECK_RECOVERY:
   case V_TCHECK_REMOVAL:
   case V_TCHECK_WIDTH:
   case V_TCHECK_PERIOD:
   case V_TCHECK_SKEW:
      {
         assert(vlog_params(tcheck) >= 3);

         // IEEE 1800-2017, 31.3
         //             ev_0   ev_1     Fail condition
         // -----------------------------------------------------------------
         // $setup     stamp   check   check - limit <  stamp < check
         // $hold      stamp   check   stamp         <= check < stamp + limit
         // $removal   check   stamp   check - limit <  stamp < check
         // $recovery  stamp   check   stamp         <= check < stamp + limit
         // $width     stamp   check   check - limit <  stamp < check - threshold
         // $period    stamp   check   check - limit <  stamp < check
         // $skew      stamp   check   check         >  stamp + limit
         //
         // The inequalities convert to:
         //    limit >  check - stamp  >  0
         //    limit >  check - stamp  >= 0

         int stamp_index = (tkind == V_TCHECK_REMOVAL) ? 1 : 0;
         int check_index = (tkind == V_TCHECK_REMOVAL) ? 0 : 1;

         bool fail_simul = (tkind == V_TCHECK_HOLD ||
                            tkind == V_TCHECK_RECOVERY);

         vlog_node_t v_stamp = vlog_param(tcheck, stamp_index);
         vlog_node_t v_check = vlog_param(tcheck, check_index);
         vlog_node_t v_limit = vlog_param(tcheck, 2);

         assert(vlog_kind(v_stamp) == V_TCHECK_EVENT);
         assert(vlog_kind(v_check) == V_TCHECK_EVENT);

         vlog_node_t sig_stamp = vlog_param(v_stamp, 0);
         vlog_node_t sig_check = vlog_param(v_check, 0);

         mir_value_t trig_stamp = vlog_lower_trigger(g, sig_stamp);
         mir_value_t trig_check = vlog_lower_trigger(g, sig_check);

         mir_value_t trigger = vlog_or_triggers(g, 2, trig_stamp, trig_check);
         if (mir_is_null(trigger)) {
            // Both are selects outside of the range
            mir_block_t idle_bb = mir_add_block(g->mu);
            mir_build_return(g->mu, MIR_NULL_VALUE);
            mir_set_cursor(g->mu, idle_bb, MIR_APPEND);
            mir_build_wait(g->mu, idle_bb);
            break;
         }

         // Enabled before the initial blocks start so a change at time zero
         // is not missed
         mir_build_sched_event(g->mu, trigger, MIR_NULL_VALUE);

         mir_type_t t_time = mir_time_type(g->mu);
         mir_value_t t_zero = mir_const(g->mu, t_time, 0);
         mir_value_t stamp_var = mir_add_var(g->mu, t_time,  MIR_NULL_STAMP,
                                             ident_new("stamp"), 0);

         // No time stamp before the first stamp event: any check event
         // is far enough from this one
         mir_value_t never = mir_const(g->mu, t_time, INT64_MIN / 2);
         mir_build_store(g->mu, stamp_var, never);

         // A check with a notifier may run more than once at the same time
         // so save the time of the event before the last one as well
         mir_value_t prev_var = mir_add_var(g->mu, t_time,  MIR_NULL_STAMP,
                                            ident_new("prev"), 0);
         mir_build_store(g->mu, prev_var, never);
         mir_value_t fired_var = mir_add_var(g->mu, t_time,  MIR_NULL_STAMP,
                                             ident_new("fired"), 0);
         mir_build_store(g->mu, fired_var, never);
         mir_build_return(g->mu, MIR_NULL_VALUE);

         mir_block_t start_bb = mir_add_block(g->mu);
         assert(start_bb.id == 1);

         mir_set_cursor(g->mu, start_bb, MIR_APPEND);

         // Get current time
         ident_t now_func =
            ident_new("STD.STANDARD.NOW()25STD.STANDARD.DELAY_LENGTH");
         mir_value_t pkg = mir_build_link_package(g->mu, well_known(W_STD_STANDARD));
         mir_value_t args[1] = { pkg };
         mir_value_t now = mir_build_fcall(g->mu, now_func, t_time, MIR_NULL_STAMP,
                                           args, ARRAY_LEN(args));

         // Check if events occured at this simulation time
         mir_value_t stamp_cond = vlog_lower_tcheck_event(g, v_stamp);
         mir_value_t check_cond = vlog_lower_tcheck_event(g, v_check);

         mir_block_t check_bb = mir_add_block(g->mu);
         mir_block_t stamp_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, check_cond, check_bb, stamp_bb);

         // Check time limit if check was active
         mir_set_cursor(g->mu, check_bb, MIR_APPEND);
         mir_value_t last_stamp = mir_build_load(g->mu, stamp_var);
         mir_value_t repeat =
            mir_build_cmp(g->mu, MIR_CMP_EQ, last_stamp, now);
         mir_value_t prev = mir_build_load(g->mu, prev_var);
         mir_value_t stamp = tkind == V_TCHECK_SKEW ? last_stamp
            : mir_build_select(g->mu, t_time, repeat, prev, last_stamp);
         mir_value_t diff_time = mir_build_sub(g->mu, t_time, now, stamp);

         mir_value_t table = vlog_sdf_table(g, tcheck, 0);
         mir_value_t limit_time;
         if (mir_is_null(table))
            limit_time = vlog_tcheck_limit(g, vlog_lower_rvalue(g, v_limit));
         else
            limit_time = mir_build_load(g->mu, table);

         mir_value_t ok = mir_build_cmp(g->mu, MIR_CMP_GEQ, diff_time, limit_time);

         mir_value_t threshold = MIR_NULL_VALUE;
         if (!mir_is_null(table) || vlog_params(tcheck) > 4) {
            // Shorter pulses are not reported and nor are events which are
            // closer than the negative limit of $setuphold or $recrem
            if (mir_is_null(table))
               threshold = vlog_tcheck_limit(
                  g, vlog_lower_rvalue(g, vlog_param(tcheck, 4)));
            else
               threshold = mir_build_load(g->mu, vlog_sdf_table(g, tcheck, 1));
            mir_value_t ignore =
               mir_build_cmp(g->mu, MIR_CMP_LEQ, diff_time, threshold);
            ok = mir_build_or(g->mu, ok, ignore);
         }

         if (tkind == V_TCHECK_SKEW) {
            // Too late after the reference event unless there was none
            // or it is at the same time
            mir_value_t late =
               mir_build_cmp(g->mu, MIR_CMP_GT, diff_time, limit_time);
            mir_value_t none =
               mir_build_cmp(g->mu, MIR_CMP_EQ, stamp, never);
            ok = mir_build_or(g->mu, mir_build_not(g->mu, late),
                              mir_build_or(g->mu, none, stamp_cond));
         }

         mir_value_t stamp_display = stamp;
         if (fail_simul) {
            // Simultaneous events violate the check unless the limit is
            // zero
            mir_value_t stamp_cond_n = mir_build_not(g->mu, stamp_cond);
            mir_value_t zero_limit =
               mir_build_cmp(g->mu, MIR_CMP_LEQ, limit_time, t_zero);
            if (!mir_is_null(threshold))
               zero_limit =
                  mir_build_or(g->mu, zero_limit,
                               mir_build_cmp(g->mu, MIR_CMP_GT, threshold,
                                             t_zero));
            mir_value_t simul_ok = mir_build_or(g->mu, stamp_cond_n,
                                                zero_limit);
            ok = mir_build_and(g->mu, ok, simul_ok);
            stamp_display = mir_build_select(g->mu, t_time, stamp_cond,
                                             now, stamp);
         }

         // Initial values are not violations
         ok = mir_build_or(g->mu, ok,
                           mir_build_cmp(g->mu, MIR_CMP_EQ, now, t_zero));

         mir_value_t fired = mir_build_load(g->mu, fired_var);
         ok = mir_build_or(g->mu, ok,
                           mir_build_cmp(g->mu, MIR_CMP_EQ, fired, now));

         mir_block_t fire_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, ok, stamp_bb, fire_bb);

         mir_set_cursor(g->mu, fire_bb, MIR_APPEND);
         mir_build_store(g->mu, fired_var, now);
         mir_value_t locus = mir_build_debug_locus(g->mu, vlog_to_object(tcheck));
         mir_build_tcheck(g->mu, stamp_display, limit_time, locus);

         if (vlog_params(tcheck) > 3
             && vlog_kind(vlog_param(tcheck, 3)) != V_EMPTY)
            vlog_lower_notifier(g, vlog_param(tcheck, 3));

         mir_build_jump(g->mu, stamp_bb);

         // Store time if stamp was active
         mir_set_cursor(g->mu, stamp_bb, MIR_APPEND);
         mir_block_t sample_bb = mir_add_block(g->mu);
         mir_block_t wait_bb = mir_add_block(g->mu);
         mir_build_cond(g->mu, stamp_cond, sample_bb, wait_bb);

         mir_set_cursor(g->mu, sample_bb, MIR_APPEND);
         mir_value_t old = mir_build_load(g->mu, stamp_var);
         mir_value_t again = mir_build_cmp(g->mu, MIR_CMP_EQ, old, now);
         mir_value_t keep = mir_build_load(g->mu, prev_var);
         mir_build_store(g->mu, prev_var,
                         mir_build_select(g->mu, t_time, again, keep, old));
         mir_build_store(g->mu, stamp_var, now);
         mir_build_jump(g->mu, wait_bb);

         mir_set_cursor(g->mu, wait_bb, MIR_APPEND);
         mir_build_wait(g->mu, start_bb);
      }
      break;

   // TODO: Support other timing check kinds
   default:
      break;
   }
}

static void vlog_lower_cleanup(vlog_gen_t *g)
{
   if (g->temps != NULL)
      ihash_free(g->temps);

   if (g->shared != NULL)
      hset_free(g->shared);

   if (g->statics != NULL)
      hash_free(g->statics);

   ACLEAR(g->saved);
   ACLEAR(g->samples);
}

static void vlog_lower_deferred(mir_unit_t *mu, object_t *obj)
{
   vlog_node_t v = vlog_from_object(obj);
   assert(v != NULL);

   vlog_gen_t g = {
      .mu  = mu,
      .mir = mir_get_context(mu),
   };

   switch (vlog_kind(v)) {
   case V_ALWAYS:
      vlog_lower_always(&g, v);
      break;
   case V_INITIAL:
      vlog_lower_initial(&g, v);
      break;
   case V_FINAL:
      vlog_lower_final(&g, v);
      break;
   case V_ASSIGN:
      vlog_lower_assign_process(&g, v);
      break;
   case V_NET_DECL:
      vlog_lower_net_process(&g, v);
      break;
   case V_GATE_INST:
      vlog_lower_gate_inst(&g, v);
      break;
   case V_PORT_MAP:
      vlog_lower_port_map(&g, v);
      break;
   case V_TCHECK:
      vlog_lower_tcheck(&g, v);
      break;
   default:
      CANNOT_HANDLE(v);
   }

   mir_optimise(mu, MIR_PASS_O1);

   vlog_lower_cleanup(&g);
}

static bool vlog_is_wired_net(vlog_node_t v)
{
   if (vlog_kind(v) == V_REF || vlog_kind(v) == V_PORT_DECL)
      return vlog_has_ref(v) && vlog_is_wired_net(vlog_ref(v));
   else if (vlog_kind(v) != V_NET_DECL)
      return false;

   switch (vlog_subkind(v)) {
   case V_NET_WAND:
   case V_NET_WOR:
   case V_NET_TRIAND:
   case V_NET_TRIOR:
      return true;
   default:
      return false;
   }
}

static mir_value_t vlog_wired_resolution(vlog_gen_t *g, vlog_node_t net)
{
   assert(vlog_is_wired_net(net));

   const vlog_net_kind_t kind = vlog_subkind(net);
   const char *name = kind == V_NET_WAND || kind == V_NET_TRIAND
      ? "NVC.VERILOG.T_WAND$resolution" : "NVC.VERILOG.T_WOR$resolution";

   mir_type_t t_net_value = mir_int_type(g->mu, 0, 255);
   mir_type_t t_resolution = mir_resolution_type(g->mu, t_net_value);
   mir_value_t pkg =
      mir_build_package_init(g->mu, well_known(W_NVC_VERILOG), MIR_NULL_VALUE);

   return mir_build_link_var(g->mu, pkg, ident_new(name), t_resolution);
}

static int vlog_local_size(vlog_node_t v)
{
   const unsigned nelems = vlog_size(v);
   if (nelems > INT32_MAX)
      fatal_at(vlog_loc(v), "sorry, %pQ has more than the maximum supported "
               "%d elements", vlog_ident(v), INT32_MAX);

   return nelems;
}

static unsigned vlog_signal_size(vlog_node_t v, const type_info_t *ti)
{
   // The runtime keeps several values with one byte for each bit

   const unsigned nelems = vlog_size(v);
   if (nelems == VLOG_SIZE_MAX)
      fatal_at(vlog_loc(v), "sorry, %pQ is larger than the maximum supported "
               "%u bits", vlog_ident(v), MAX_SIGNAL_BYTES);

   const uint64_t total = (uint64_t)ti->size * nelems;
   if (total * ti->elemsz > MAX_SIGNAL_BYTES)
      fatal_at(vlog_loc(v), "sorry, %pQ has %"PRIu64" bits which is more than "
               "the maximum supported %u", vlog_ident(v), total,
               MAX_SIGNAL_BYTES / ti->elemsz);

   return total;
}

static void vlog_lower_net_value(vlog_gen_t *g, vlog_node_t v, tree_t wrap)
{
   // The value in the declaration of a net is a continuous assignment

   mir_type_t t_offset = mir_offset_type(g->mu);

   ident_t parent = mir_get_name(g->mu, MIR_NULL_VALUE);
   ident_t sym = ident_sprintf("%s.%s#assign", istr(parent),
                               istr(vlog_ident(v)));
   mir_defer(g->mir, sym, parent, MIR_UNIT_PROCESS,
             vlog_lower_deferred, vlog_to_object(v));

   mir_value_t self = mir_build_context_upref(g->mu, 0);
   mir_value_t args[] = { self };
   mir_value_t closure = mir_build_closure(g->mu, sym, t_offset, args, 1);
   mir_value_t locus = mir_build_debug_locus(g->mu, tree_to_object(wrap));

   mir_build_process_init(g->mu, closure, locus);
}

static void vlog_lower_net_decl(vlog_gen_t *g, vlog_node_t v, tree_t wrap,
                                mir_value_t resfn)
{
   mir_type_t t_net_value = mir_int_type(g->mu, 0, 255);
   mir_type_t t_net_signal = mir_signal_type(g->mu, t_net_value);
   mir_type_t t_offset = mir_offset_type(g->mu);

   assert(wrap != NULL);

   const type_info_t *ti = vlog_decl_info(g, v);
   const int total_size = vlog_signal_size(v, ti);

   mir_value_t value = mir_const(g->mu, t_net_value, LOGIC_Z);
   mir_value_t count = mir_const(g->mu, t_offset, total_size);
   mir_value_t size = mir_const(g->mu, t_offset, 1);
   mir_value_t flags = mir_const(g->mu, t_offset, NET_F_R_IDENT);
   mir_value_t locus = mir_build_debug_locus(g->mu, tree_to_object(wrap));

   mir_value_t signal = mir_build_init_signal(g->mu, t_net_value, count, size,
                                              value, flags, locus,
                                              MIR_NULL_VALUE);

   if (vlog_is_wired_net(v))
      resfn = vlog_wired_resolution(g, v);

   mir_build_resolve_signal(g->mu, signal, resfn);

   mir_value_t var = mir_add_var(g->mu, t_net_signal, MIR_NULL_STAMP,
                                 vlog_ident(v), MIR_VAR_SIGNAL);
   mir_build_store(g->mu, var, signal);

   mir_put_object(g->mu, v, var);
}

static void vlog_lower_default_init(vlog_gen_t *g, mir_value_t ptr,
                                    vlog_node_t d, int nelems);

static void vlog_lower_watch(vlog_gen_t *g, vlog_node_t v, mir_value_t ptr,
                             tree_t wrap)
{
   // Create the event for the processes which wait for a change of the
   // value of a dynamic array

   const array_type_t type = vlog_array_type(v);

   array_info_t info;
   vlog_get_array_info(g, type.elem, &info);

   mir_type_t t_logic = mir_logic_type(g->mu);
   mir_type_t t_offset = mir_offset_type(g->mu);
   mir_type_t t_signal = mir_signal_type(g->mu, t_logic);

   mir_value_t one = mir_const(g->mu, t_offset, 1);
   mir_value_t init = mir_const(g->mu, t_logic, LOGIC_0);
   mir_value_t flags = mir_const(g->mu, t_offset, SIG_F_HIDDEN);
   mir_value_t locus = mir_build_debug_locus(g->mu, tree_to_object(wrap));

   mir_value_t signal = mir_build_init_signal(g->mu, t_logic, one, one, init,
                                              flags, locus, MIR_NULL_VALUE);

   ident_t name = ident_sprintf("%s$change", istr(vlog_ident(v)));
   mir_value_t var =
      mir_add_var(g->mu, t_signal, MIR_NULL_STAMP, name, MIR_VAR_SIGNAL);
   mir_build_store(g->mu, var, signal);

   mir_put_object(g->mu, vlog_loc(v), var);

   mir_value_t handle = mir_build_load(g->mu, ptr);
   if (vlog_is_assoc_dim(type.dim))
      handle = vlog_ensure_assoc(g, &info, type.dim, handle);
   else
      handle = vlog_ensure_array(g, &info, handle);

   handle = vlog_string_op(g, ARRAY_WATCH, vlog_handle_type(g), 2, handle,
                           signal);
   mir_build_store(g->mu, ptr, handle);
}

static void vlog_lower_var_decl(vlog_gen_t *g, vlog_node_t v, tree_t wrap)
{
   const type_info_t *ti = vlog_decl_info(g, v);

   if (vlog_is_handle_object(v)) {
      const int nelems = vlog_size(v);

      mir_type_t type = ti->type;
      if (nelems > 1)
         type = mir_carray_type(g->mu, nelems, type);

      mir_value_t var = mir_add_var(g->mu, type, MIR_NULL_STAMP,
                                    vlog_ident(v), 0);
      mir_put_object(g->mu, v, var);

      if (vlog_has_value(v)) {
         mir_value_t init = vlog_lower_initial_value(g, v, vlog_value(v), ti);
         vlog_store_object(g, var, nelems, init);
      }
      else
         vlog_lower_default_init(g, var, v, nelems);

      if (vlog_is_watched(v))
         vlog_lower_watch(g, v, var, wrap);
      return;
   }

   mir_type_t t_offset = mir_offset_type(g->mu);

   const int total_size = vlog_signal_size(v, ti);

   assert(wrap != NULL);

   mir_value_t value;
   if (vlog_has_value(v)) {
      mir_value_t tmp = MIR_NULL_VALUE;
      if (total_size > 1) {
         mir_type_t t_elem = mir_logic_type(g->mu);
         mir_type_t t_array = mir_carray_type(g->mu, total_size, t_elem);
         tmp = vlog_get_temp(g, t_array);
      }

      mir_value_t cast = vlog_lower_initial_value(g, v, vlog_value(v), ti);
      if (mir_get_class(g->mu, ti->unpacked) == MIR_TYPE_REAL)
         value = cast;
      else
         value = mir_build_unpack(g->mu, cast, 0, tmp);
   }
   else if (mir_get_class(g->mu, ti->unpacked) == MIR_TYPE_REAL)
      value = mir_const_real(g->mu, ti->unpacked, 0.0);
   else if (vlog_has_mixed_members(g, vlog_type(v))) {
      const int nelems = vlog_size(v);
      mir_value_t elem = vlog_lower_type_default(g, vlog_type(v));
      mir_value_t all =
         vlog_repeat_vector(g, vlog_object_type(g, ti, nelems), elem, nelems);
      value = mir_build_unpack(g->mu, all, 0, vlog_add_bits(g, total_size));
   }
   else
      value = mir_const(g->mu, ti->unpacked,
                        ti->twostate || opt_get_int(OPT_INIT_ZERO)
                        ? LOGIC_0 : LOGIC_X);

   mir_value_t count = mir_const(g->mu, t_offset, total_size);
   mir_value_t size = mir_const(g->mu, t_offset, ti->elemsz);
   mir_value_t flags = mir_const(g->mu, t_offset, 0);
   mir_value_t locus = mir_build_debug_locus(g->mu, tree_to_object(wrap));

   mir_value_t signal = mir_build_init_signal(g->mu, ti->unpacked, count, size,
                                              value, flags, locus,
                                              MIR_NULL_VALUE);

   mir_value_t var = mir_add_var(g->mu, ti->signal, MIR_NULL_STAMP,
                                 vlog_ident(v), MIR_VAR_SIGNAL);
   mir_build_store(g->mu, var, signal);

   mir_put_object(g->mu, v, var);
}

static void vlog_lower_port_decl(vlog_gen_t *g, vlog_node_t v)
{
   const type_info_t *ti = vlog_decl_info(g, v);

   mir_type_t type;
   vlog_node_t d = vlog_ref(v);
   if (vlog_kind(d) == V_NET_DECL) {
      mir_type_t t_net_value = mir_int_type(g->mu, 0, 255);
      type = mir_signal_type(g->mu, t_net_value);
   }
   else
      type = ti->signal;

   mir_value_t p = mir_add_param(g->mu, type, MIR_NULL_STAMP, vlog_ident(v));

   mir_value_t var = mir_add_var(g->mu, type, MIR_NULL_STAMP,
                                 vlog_ident(v), MIR_VAR_SIGNAL);
   mir_build_store(g->mu, var, p);

   mir_put_object(g->mu, v, var);
   mir_put_object(g->mu, d, var);
}

static void vlog_lower_genvar_decl(vlog_gen_t *g, vlog_node_t v)
{
   const type_info_t *ti = vlog_decl_info(g, v);

   mir_value_t var = mir_add_var(g->mu, ti->type, MIR_NULL_STAMP,
                                 vlog_ident(v), 0);
   mir_build_store(g->mu, var, mir_const_vec(g->mu, ti->type, ~0, ~0));

   mir_put_object(g->mu, v, var);
}

static void vlog_lower_default_init(vlog_gen_t *g, mir_value_t ptr,
                                    vlog_node_t d, int nelems)
{
   vlog_node_t dt = vlog_type(d);

   const bool dynamic = vlog_decl_info(g, d) == g->handle;

   mir_value_t init;
   if (dynamic)
      init = vlog_empty_array(g);
   else if (vlog_is_real(dt))
      init = vlog_lower_default_value(g, vlog_decl_info(g, d));
   else
      init = vlog_lower_type_default(g, dt);

   if (nelems > 1 && !dynamic && vlog_has_mixed_members(g, dt)) {
      // The planes of a four-state value may be different.  Must not add
      // blocks here as the cursor may be in the middle of the entry block.
      mir_type_t t_offset = mir_offset_type(g->mu);
      mir_value_t zero = mir_const(g->mu, t_offset, 0);
      mir_value_t first = mir_build_array_ref(g->mu, ptr, zero);
      mir_build_store(g->mu, first, init);

      for (int done = 1; done < nelems; done *= 2) {
         mir_value_t next = mir_const(g->mu, t_offset, done);
         mir_value_t count =
            mir_const(g->mu, t_offset, MIN(done, nelems - done));
         mir_build_copy(g->mu, mir_build_array_ref(g->mu, ptr, next), first,
                        count);
      }
   }
   else if (nelems > 1) {
      mir_type_t t_offset = mir_offset_type(g->mu);
      mir_build_set(g->mu, ptr, init, mir_const(g->mu, t_offset, nelems));
   }
   else
      mir_build_store(g->mu, ptr, init);
}

static void vlog_lower_static_init(vlog_gen_t *g, mir_value_t ptr,
                                   vlog_node_t d, const type_info_t *ti,
                                   int nelems)
{
   if (vlog_is_static_init(d))
      mir_build_store(g->mu, ptr,
                      vlog_lower_initial_value(g, d, vlog_value(d), ti));
   else
      vlog_lower_default_init(g, ptr, d, nelems);
}

static void vlog_lower_static_local(vlog_gen_t *g, vlog_node_t d,
                                    const type_info_t *ti, int nelems)
{
   // Variables declared in a block of a procedure are static unless
   // declared automatic: initialise them once when the process is reset
   // and keep the value each time the block is entered

   unsigned pos;
   mir_block_t cur = mir_get_cursor(g->mu, &pos);

   mir_block_t entry = mir_get_block(g->mu, 0);
   const bool in_entry = mir_equals(cur, entry);

   if (!in_entry)
      mir_set_cursor(g->mu, entry, 0);

   mir_value_t ptr = vlog_add_local(g, d, ti, nelems, 0);
   vlog_lower_static_init(g, ptr, d, ti, nelems);

   if (!in_entry) {
      if (!mir_equals(mir_get_cursor(g->mu, NULL), entry)) {
         // The initial value has a loop or condition: the code that was in
         // the entry block follows it
         mir_block_t tail = mir_split_block(g->mu, entry);
         mir_build_jump(g->mu, tail);
      }

      mir_set_cursor(g->mu, cur, pos);
   }
}

static void vlog_lower_static_storage(vlog_gen_t *g, vlog_node_t tf)
{
   // The variables of a static task or function exist once in each instance
   // and keep their value between calls: see 1800-2023 section 13.3.1

   vlog_node_t *list LOCAL = NULL;
   const unsigned count = vlog_static_locals(tf, &list);

   for (unsigned i = 0; i < count; i++) {
      vlog_node_t d = list[i];
      const type_info_t *ti = vlog_decl_info(g, d);
      const int nelems = vlog_kind(d) == V_LOCAL_DECL ? vlog_local_size(d) : 1;

      mir_type_t type = ti->type;
      if (nelems > 1)
         type = mir_carray_type(g->mu, nelems, ti->type);

      ident_t name = ident_prefix(vlog_ident(tf), vlog_ident(d), '.');

      mir_value_t var = mir_add_var(g->mu, type, ti->stamp, name, 0);
      mir_put_object(g->mu, d, var);

      vlog_lower_static_init(g, var, d, ti, nelems);
   }
}

static void vlog_find_package_locals(vlog_gen_t *g, vlog_node_t tf)
{
   // Find the variables of a subroutine that are stored in the package

   if (g->constfunc || !(vlog_flags(tf) & VLOG_F_PACKAGE))
      return;

   vlog_node_t *list LOCAL = NULL;
   const unsigned count = vlog_static_locals(tf, &list);
   if (count == 0)
      return;

   g->statics = hash_new(16);

   for (unsigned i = 0; i < count; i++)
      hash_put(g->statics, list[i], tf);
}

static void vlog_lower_locals(vlog_gen_t *g, vlog_node_t v)
{
   const bool is_process = mir_get_kind(g->mu) == MIR_UNIT_PROCESS;

   const int ndecls = vlog_decls(v);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(v, i);
      switch (vlog_kind(d)) {
      case V_LOCAL_DECL:
      case V_VAR_DECL:
         {
            int hops;
            if (!mir_is_null(mir_search_object(g->mu, d, &hops)))
               break;   // Static variable declared inside a fork
            else if (vlog_package_subr(g, d) != NULL
                     || (!g->constfunc && vlog_is_package_var(d)))
               break;   // Stored in the package

            const type_info_t *ti = vlog_decl_info(g, d);

            const int nelems = vlog_local_size(d);

            if (vlog_has_value(d)
                && !(is_process && vlog_is_static_init(d))) {
               mir_value_t ptr = vlog_add_local(g, d, ti, nelems, 0);
               mir_value_t init = vlog_lower_initial_value(g, d, vlog_value(d), ti);
               vlog_store_object(g, ptr, nelems, init);
            }
            else if (is_process && !(vlog_flags(d) & VLOG_F_AUTOMATIC))
               vlog_lower_static_local(g, d, ti, nelems);
            else {
               mir_value_t ptr = vlog_add_local(g, d, ti, nelems, 0);
               vlog_lower_default_init(g, ptr, d, nelems);
            }
         }
         break;
      case V_PARAM_DECL:   // Same as a local parameter in a block
      case V_LOCALPARAM:
         if (vlog_ranges(d) > 0)
            break;   // References use a constant table
         else {
            const type_info_t *ti = vlog_decl_info(g, d);

            mir_value_t var = vlog_add_local(g, d, ti, 1, MIR_VAR_CONST);

            mir_value_t init = vlog_lower_as_object(g, vlog_value(d), ti);
            mir_build_store(g->mu, var, init);
         }
         break;
      case V_TYPE_DECL:
      case V_IMPORT_DECL:
      case V_ENUM_DECL:
      case V_STRUCT_DECL:
      case V_UNION_DECL:
         break;
      default:
         CANNOT_HANDLE(d);
      }
   }
}

static mir_value_t vlog_load_static(vlog_gen_t *g, vlog_node_t d,
                                    mir_value_t ptr)
{
   // Value of a variable of a subroutine when it returns: a static one
   // still has the same value in the next call

   mir_value_t value = mir_build_load(g->mu, ptr);

   if (!vlog_is_static_local(g, d))
      return value;
   else if (vlog_is_dynamic(d))
      return vlog_string_op(g, ARRAY_SHARE, vlog_handle_type(g), 1, value);
   else if (vlog_holds_arrays(d))
      return vlog_share_value(g, vlog_shape_of(d), value);
   else
      return value;
}

static bool vlog_is_copy_function(vlog_node_t v)
{
   // Function added by the parser for "new" with an object

   return vlog_ports(v) == 2 && vlog_has_type(v)
      && vlog_kind(vlog_type(v)) == V_CLASS_DECL
      && strstr(istr(vlog_ident(v)), "$copy") != NULL;
}

static void vlog_lower_copy_check(vlog_gen_t *g, vlog_node_t v)
{
   // Only the members of the class of the handle are copied

   vlog_node_t class = vlog_type(v), from = vlog_port(v, 1);
   mir_value_t handle = mir_build_load(g->mu, vlog_get_local(g, from));
   mir_value_t context = vlog_class_pointer(g, class, handle, from);
   mir_type_t t_handle = vlog_handle_type(g);

   mir_block_t bad_bb = mir_add_block(g->mu);
   mir_block_t cont_bb = mir_add_block(g->mu);

   mir_value_t same = mir_build_test(
      g->mu, mir_build_binary(g->mu, MIR_VEC_CASE_EQ, t_handle,
                              vlog_object_table(g, class, context),
                              vlog_class_table(g, class)));
   mir_build_cond(g->mu, same, cont_bb, bad_bb);

   mir_set_cursor(g->mu, bad_bb, MIR_APPEND);
   vlog_class_pointer(g, class, mir_const_vec(g->mu, t_handle, 0, 0), v);
   mir_build_unreachable(g->mu, MIR_NULL_VALUE);

   mir_set_cursor(g->mu, cont_bb, MIR_APPEND);
}

static void vlog_lower_func_decl(mir_unit_t *mu, object_t *obj)
{
   vlog_node_t v = vlog_from_object(obj);
   assert(vlog_kind(v) == V_FUNC_DECL);

   vlog_gen_t g = {
      .mu  = mu,
      .mir = mir_get_context(mu),
   };

   const type_info_t *ti = NULL;
   if (vlog_has_type(v)) {
      ti = vlog_type_info(&g, vlog_type(v));
      mir_set_result(mu, ti->type);
   }

   ident_t parent = mir_get_parent(mu);
   if (parent == NULL) {
      const char *name = istr(mir_get_name(mu, MIR_NULL_VALUE));
      g.constfunc = strstr(name, "@const") != NULL;
   }
   else {
      mir_type_t t_context = mir_context_type(mu, mir_get_parent(mu));
      mir_add_param(mu, t_context, MIR_NULL_STAMP, ident_new("context"));
   }

   vlog_find_package_locals(&g, v);
   vlog_find_shared(&g, v);

   const int nports = vlog_ports(v);
   mir_value_t *ptrs LOCAL = xmalloc_array(nports, sizeof(mir_value_t));
   mir_value_t *locals LOCAL = xmalloc_array(nports, sizeof(mir_value_t));
   for (int i = 0; i < nports; i++) {
      vlog_node_t port = vlog_port(v, i);
      const type_info_t *pti = vlog_decl_info(&g, port);
      ident_t name = vlog_ident(port);

      ptrs[i] = MIR_NULL_VALUE;

      if (vlog_is_ref_port(port)) {
         vlog_lower_ref_port(&g, v, i);
         continue;
      }

      const bool is_static = vlog_is_static_local(&g, port);
      if (is_static)
         locals[i] = vlog_get_local(&g, port);
      else
         locals[i] = vlog_add_local(&g, port, pti, 1, 0);

      if (vlog_subkind(port) == V_PORT_INPUT) {
         mir_value_t param = mir_add_param(mu, pti->type, pti->stamp, name);
         mir_build_store(mu, locals[i], param);
      }
      else {
         mir_type_t t_pointer = mir_pointer_type(mu, pti->type);
         ptrs[i] = mir_add_param(mu, t_pointer, pti->stamp, name);

         // A static argument of kind output keeps its last value
         if (!is_static || vlog_subkind(port) == V_PORT_INOUT)
            mir_build_store(mu, locals[i], mir_build_load(mu, ptrs[i]));

         if (mir_is_null(g.exit))
            g.exit = mir_add_block(mu);   // Copy out before returning
      }
   }

   if (ti != NULL && !vlog_is_static_local(&g, v)) {
      mir_value_t result = mir_add_var(mu, ti->type, ti->stamp, vlog_ident(v), 0);
      mir_put_object(mu, v, result);

      mir_build_store(mu, result, vlog_lower_type_default(&g, vlog_type(v)));
   }

   gen_stack_t gs = {};

   if (vlog_is_copy_function(v))
      vlog_lower_copy_check(&g, v);

   vlog_lower_locals(&g, v);
   vlog_lower_stmts(&g, v, &gs);

   if (!mir_is_null(g.exit)) {
      if (!mir_block_finished(mu, MIR_NULL_BLOCK))
         mir_build_jump(mu, g.exit);

      mir_set_cursor(mu, g.exit, MIR_APPEND);

      for (int i = 0; i < nports; i++) {
         if (!mir_is_null(ptrs[i])) {
            vlog_node_t port = vlog_port(v, i);
            mir_value_t local = vlog_get_local(&g, port);
            mir_build_store(mu, ptrs[i], vlog_load_static(&g, port, local));
         }
      }
   }

   if (!mir_block_finished(mu, MIR_NULL_BLOCK)) {
      mir_value_t value = MIR_NULL_VALUE;
      if (ti != NULL)
         value = vlog_load_static(&g, v, vlog_get_local(&g, v));

      mir_build_return(mu, value);
   }

   mir_optimise(mu, MIR_PASS_O1);
   vlog_lower_cleanup(&g);
}

static void vlog_lower_task_decl(mir_unit_t *mu, object_t *obj)
{
   vlog_node_t v = vlog_from_object(obj);
   assert(vlog_kind(v) == V_TASK_DECL);

   vlog_gen_t g = {
      .mu   = mu,
      .mir  = mir_get_context(mu),
      .exit = mir_add_block(mu),
   };

   mir_type_t t_context = mir_context_type(mu, mir_get_parent(mu));
   mir_add_param(mu, t_context, MIR_NULL_STAMP, ident_new("context"));

   vlog_find_package_locals(&g, v);
   vlog_find_shared(&g, v);

   const int nports = vlog_ports(v);
   mir_value_t *ptrs LOCAL = xmalloc_array(nports, sizeof(mir_value_t));
   for (int i = 0; i < nports; i++) {
      vlog_node_t port = vlog_port(v, i);
      const type_info_t *pti = vlog_decl_info(&g, port);
      ident_t name = vlog_ident(port);

      if (vlog_is_ref_port(port)) {
         vlog_lower_ref_port(&g, v, i);
         continue;
      }

      const bool is_static = vlog_is_static_local(&g, port);
      mir_value_t local;
      if (is_static)
         local = vlog_get_local(&g, port);
      else
         local = vlog_add_local(&g, port, pti, 1, 0);

      if (vlog_subkind(port) == V_PORT_INPUT) {
         mir_value_t param = mir_add_param(mu, pti->type, pti->stamp, name);
         mir_build_store(mu, local, param);
      }
      else {
         mir_type_t t_pointer = mir_pointer_type(mu, pti->type);
         mir_value_t param = mir_add_param(mu, t_pointer, pti->stamp, name);

         // A static argument of kind output keeps its last value
         if (!is_static || vlog_subkind(port) == V_PORT_INOUT)
            mir_build_store(mu, local, mir_build_load(mu, param));

         // The task may suspend so the pointer must be kept in a
         // variable rather than read from the parameter at the end
         ident_t pname = ident_sprintf("%s.ptr", istr(name));
         ptrs[i] = mir_add_var(mu, t_pointer, pti->stamp, pname, 0);
         mir_build_store(mu, ptrs[i], param);
      }
   }

   block_info_t block = {
      .name    = vlog_ident(v),
      .exit_bb = g.exit,
      .mark    = vlog_lower_fork_mark(&g, v),
      .is_task = true,
      .number  = vlog_ival(v),
   };

   gen_stack_t top = {};
   gen_stack_t gs = vlog_push_block(&top, &block);

   vlog_lower_locals(&g, v);
   vlog_lower_stmts(&g, v, &gs);

   if (!mir_block_finished(mu, MIR_NULL_BLOCK))
      mir_build_jump(mu, g.exit);

   mir_set_cursor(mu, g.exit, MIR_APPEND);

   for (int i = 0; i < nports; i++) {
      vlog_node_t port = vlog_port(v, i);
      if (vlog_subkind(port) == V_PORT_INPUT || vlog_is_ref_port(port))
         continue;

      mir_value_t local = vlog_get_local(&g, port);

      mir_value_t ptr = mir_build_load(mu, ptrs[i]);
      mir_value_t result = vlog_load_static(&g, port, local);
      mir_build_store(mu, ptr, result);
   }


   mir_build_return(mu, MIR_NULL_VALUE);

   mir_optimise(mu, MIR_PASS_O1);
   vlog_lower_cleanup(&g);
}

static void vlog_add_members(vlog_gen_t *g, vlog_node_t class,
                             node_list_t *members)
{
   vlog_node_t base = vlog_base_class(class);
   if (base != NULL)
      vlog_add_members(g, base, members);

   const unsigned depth = vlog_class_depth(class);

   const int ndecls = vlog_decls(class);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(class, i);
      if (vlog_kind(d) != V_VAR_DECL)
         continue;

      const type_info_t *ti = vlog_decl_info(g, d);
      const int nelems = vlog_size(d);

      mir_type_t type = ti->type;
      if (nelems > 1)
         type = mir_carray_type(g->mu, nelems, ti->type);

      mir_value_t var = mir_add_var(g->mu, type, MIR_NULL_STAMP,
                                    vlog_property_name(d, depth), 0);
      mir_put_object(g->mu, d, var);

      APUSH(*members, d);
   }
}

static void vlog_lower_class_decl(mir_unit_t *mu, object_t *obj)
{
   vlog_node_t v = vlog_from_object(obj);
   assert(vlog_kind(v) == V_CLASS_DECL);

   vlog_gen_t g = {
      .mu  = mu,
      .mir = mir_get_context(mu),
   };

   mir_type_t t_context = mir_context_type(mu, mir_get_parent(mu));
   mir_add_param(mu, t_context, MIR_NULL_STAMP, ident_new("context"));

   // The first members are the same as in the classes that this one extends
   // so an object can also be used as one of those

   mir_value_t self = mir_add_var(mu, vlog_handle_type(&g), MIR_NULL_STAMP,
                                  ident_new("$class"), 0);

   node_list_t members = {};
   vlog_add_members(&g, v, &members);

   mir_build_store(mu, self, vlog_class_table(&g, v));

   for (int i = 0; i < members.count; i++) {
      vlog_node_t d = members.items[i];
      int hops;
      mir_value_t var = mir_search_object(mu, d, &hops);
      vlog_lower_default_init(&g, var, d, vlog_size(d));
   }

   ACLEAR(members);

   mir_build_return(mu, MIR_NULL_VALUE);

   mir_optimise(mu, MIR_PASS_O0);
   vlog_lower_cleanup(&g);
}

static mir_type_t vlog_lower_vhdl_type(mir_unit_t *mu, type_t type)
{
   if (type_eq(type, ieee_type(IEEE_STD_ULOGIC)))
      return mir_int_type(mu, 0, 8);
   else if (type_eq(type, verilog_type(VERILOG_NET_VALUE)))
      return mir_int_type(mu, 0, 255);
   else if (type_eq(type, verilog_type(VERILOG_LOGIC)))
      return mir_int_type(mu, 0, 3);

   fatal_trace("cannot lower VHDL type %pT", type);
}

static void vlog_lower_converter(mir_unit_t *mu, tree_t cf)
{
   type_t src_type = tree_type(tree_value(cf));
   type_t src_elem = type_elem_recur(src_type);
   mir_type_t t_src_elem = vlog_lower_vhdl_type(mu, src_elem);
   mir_type_t t_src_elem_signal = mir_signal_type(mu, t_src_elem);

   mir_type_t t_src_signal = t_src_elem_signal;
   if (type_is_array(src_type))
      t_src_signal = mir_uarray_type(mu, 1, t_src_elem_signal);

   mir_type_t t_offset = mir_offset_type(mu);

   type_t dst_type = tree_type(cf);
   type_t dst_elem = type_elem_recur(dst_type);
   mir_type_t t_dst_elem = vlog_lower_vhdl_type(mu, dst_elem);
   mir_type_t t_dst_elem_signal = mir_signal_type(mu, t_dst_elem);

   mir_type_t t_dst_signal = t_dst_elem_signal, t_dst = t_dst_elem;
   if (type_is_array(dst_type)) {
      t_dst = mir_uarray_type(mu, 1, t_dst_elem);
      t_dst_signal = mir_uarray_type(mu, 1, t_dst_elem_signal);
   }

   mir_value_t in = mir_add_param(mu, t_src_signal, MIR_NULL_STAMP,
                                  ident_new("src"));
   mir_value_t out = mir_add_param(mu, t_dst_signal, MIR_NULL_STAMP,
                                   ident_new("dst"));

   mir_block_t start_bb = mir_add_block(mu);
   assert(start_bb.id == 1);

   {
      mir_value_t out_nets = out, out_count = mir_const(mu, t_offset, 1);
      if (mir_is(mu, out, MIR_TYPE_UARRAY)) {
         out_nets = mir_build_unwrap(mu, out);
         out_count = mir_build_uarray_len(mu, out, 0);
      }

      mir_build_drive_signal(mu, out_nets, out_count);

      mir_value_t in_nets = in, in_count = mir_const(mu, t_offset, 1);
      if (mir_is(mu, in, MIR_TYPE_UARRAY)) {
         in_nets = mir_build_unwrap(mu, in);
         in_count = mir_build_uarray_len(mu, in, 0);
      }

      mir_build_sched_event(mu, in_nets, in_count);

      mir_build_return(mu, MIR_NULL_VALUE);
   }

   mir_set_cursor(mu, start_bb, MIR_APPEND);

   tree_t decl = tree_ref(cf);
   assert(tree_kind(decl) == T_FUNC_DECL);
   assert(type_eq(type_result(tree_type(decl)), tree_type(cf)));

   ident_t func = tree_ident2(decl);

   mir_value_t pkg = mir_build_link_package(mu, well_known(W_NVC_VERILOG));

   mir_value_t count = MIR_NULL_VALUE;
   if (mir_is(mu, in, MIR_TYPE_UARRAY)) {
      count = mir_build_uarray_len(mu, in, 0);
      in = mir_build_unwrap(mu, in);
   }

   mir_value_t resolved = mir_build_resolved(mu, in);

   mir_value_t arg;
   if (!mir_is_null(count)) {
      mir_dim_t dims[] = {
         { .left  = mir_const(mu, t_offset, 1),
           .right = count,
           .dir   = mir_const(mu, mir_bool_type(mu), RANGE_TO),
         }
      };
      arg = mir_build_wrap(mu, resolved, dims, 1);
   }
   else {
      arg = mir_build_load(mu, resolved);
      count = mir_const(mu, t_offset, 1);
   }

   mir_value_t args[] = { pkg, arg };

   mir_value_t result = mir_build_fcall(mu, func, t_dst, MIR_NULL_STAMP,
                                        args, ARRAY_LEN(args));

   if (mir_is(mu, result, MIR_TYPE_UARRAY))
      result = mir_build_unwrap(mu, result);

   if (mir_is(mu, out, MIR_TYPE_UARRAY))
      out = mir_build_unwrap(mu, out);

   mir_build_put_driver(mu, out, count, result);

   mir_build_wait(mu, start_bb);

   mir_optimise(mu, MIR_PASS_O0);
}

static void vlog_lower_convert_in(mir_unit_t *mu, object_t *obj)
{
   tree_t map = tree_from_object(obj);
   assert(tree_kind(map) == T_PARAM);

   tree_t cf = tree_value(map);
   assert(tree_kind(cf) == T_CONV_FUNC);

   vlog_lower_converter(mu, cf);
}

static void vlog_lower_convert_out(mir_unit_t *mu, object_t *obj)
{
   tree_t map = tree_from_object(obj);
   assert(tree_kind(map) == T_PARAM);

   tree_t cf = tree_name(map);
   assert(tree_kind(cf) == T_CONV_FUNC);

   vlog_lower_converter(mu, cf);
}

typedef struct {
   vlog_node_t  pack;
   hset_t      *seen;
   hset_t      *subrs;     // Called by the current initial value
   node_list_t  active;    // Variables with an unfinished initial value
   node_list_t  order;
} package_order_t;

static void vlog_order_package_var(package_order_t *po, vlog_node_t d);

static void vlog_package_order_cb(vlog_node_t v, void *context)
{
   package_order_t *po = context;

   switch (vlog_kind(v)) {
   case V_REF:
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (vlog_has_ref(v))
         break;
      // Fall-through
   default:
      return;
   }

   vlog_node_t d = vlog_ref(v);
   switch (vlog_kind(d)) {
   case V_FUNC_DECL:
   case V_TASK_DECL:
      if ((vlog_flags(d) & VLOG_F_PACKAGE) && !hset_contains(po->subrs, d)) {
         hset_insert(po->subrs, d);
         vlog_visit(d, vlog_package_order_cb, po);
      }
      return;
   case V_VAR_DECL:
      if (!vlog_is_package_var(d) || vlog_package_of(d) != po->pack)
         return;
      break;
   default:
      return;
   }

   for (int i = 0; i < po->active.count; i++) {
      if (po->active.items[i] == d)
         fatal_at(vlog_loc(d), "sorry, the initial value of %pQ depends on "
                  "the variable itself", vlog_ident(d));
   }

   vlog_order_package_var(po, d);
}

static void vlog_order_package_var(package_order_t *po, vlog_node_t d)
{
   if (hset_contains(po->seen, d))
      return;

   hset_insert(po->seen, d);

   if (vlog_has_value(d)) {
      hset_t *save = po->subrs;
      po->subrs = hset_new(4);

      APUSH(po->active, d);
      vlog_visit(vlog_value(d), vlog_package_order_cb, po);
      APOP(po->active);

      hset_free(po->subrs);
      po->subrs = save;
   }

   APUSH(po->order, d);
}

static void vlog_lower_package_vars(vlog_gen_t *g, vlog_node_t body,
                                    hash_t *map)
{
   // The initial value of a variable may call a function that reads other
   // variables in the package so these must be initialised first

   package_order_t po = { .seen = hset_new(16) };

   const int ndecls = vlog_decls(body);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) == V_VAR_DECL) {
         po.pack = vlog_package_of(d);
         vlog_order_package_var(&po, d);
      }
   }

   for (int i = 0; i < po.order.count; i++) {
      vlog_node_t d = po.order.items[i];
      vlog_lower_var_decl(g, d, hash_get(map, d));
   }

   hset_free(po.seen);
   ACLEAR(po.active);
   ACLEAR(po.order);
}

static void vlog_lower_sdf_tables(vlog_gen_t *g, vlog_node_t body)
{
   // If the design uses SDF files then each instance has a copy of the
   // delays of the module paths and the limits of the timing checks: see
   // src/rt/annotate.c

   if (!opt_get_int(OPT_SDF_ANNOTATE) || opt_get_int(OPT_NO_SPECIFY))
      return;

   mir_type_t t_time = mir_time_type(g->mu);
   mir_type_t t_offset = mir_offset_type(g->mu);

   const int nstmts = vlog_stmts(body);
   for (int i = 0, nth = 0; i < nstmts; i++) {
      vlog_node_t s = vlog_stmt(body, i);
      if (vlog_kind(s) != V_SPECIFY)
         continue;

      const int nitems = vlog_stmts(s);
      for (int j = 0; j < nitems; j++, nth++) {
         vlog_node_t d = vlog_stmt(s, j);

         mir_value_t values[12];
         int nvalues, count = 1;
         switch (vlog_kind(d)) {
         case V_PATH_DECL:
            {
               nvalues = 12;
               vlog_lower_path_values(g, d, values);

               count = 0;
               const int nterms = vlog_stmts(d);
               for (int k = 0; k < nterms; k++) {
                  int64_t left, right;
                  count += vlog_path_terminal(vlog_stmt(d, k), &left, &right);
               }

               count *= vlog_params(d);
            }
            break;
         case V_TCHECK:
            {
               nvalues = 2;

               // The limit and the threshold
               values[0] = vlog_tcheck_limit(
                  g, vlog_lower_rvalue(g, vlog_param(d, 2)));
               if (vlog_params(d) > 4)
                  values[1] = vlog_tcheck_limit(
                     g, vlog_lower_rvalue(g, vlog_param(d, 4)));
               else
                  values[1] = mir_const(g->mu, t_time, 0);
            }
            break;
         default:
            continue;
         }

         mir_type_t t_table =
            mir_carray_type(g->mu, nvalues * count, t_time);
         mir_value_t var =
            mir_add_var(g->mu, t_table, MIR_NULL_STAMP,
                        ident_sprintf("$sdf$%d", nth), 0);
         mir_put_object(g->mu, d, var);

         mir_value_t zero = mir_const(g->mu, t_offset, 0);
         mir_value_t first = mir_build_array_ref(g->mu, var, zero);
         for (int k = 0; k < nvalues; k++) {
            mir_value_t pos = mir_const(g->mu, t_offset, k);
            mir_build_store(g->mu, mir_build_array_ref(g->mu, var, pos),
                            values[k]);
         }

         // Each copy doubles the part which has a value
         for (int done = 1; done < count; ) {
            const int n = MIN(done, count - done);
            mir_value_t pos = mir_const(g->mu, t_offset, done * nvalues);
            mir_build_copy(g->mu, mir_build_array_ref(g->mu, var, pos), first,
                           mir_const(g->mu, t_offset, n * nvalues));
            done += n;
         }
      }
   }
}

void vlog_lower_instance(mir_context_t *mc, vlog_node_t body, ident_t parent,
                         tree_t trans)
{
   assert(vlog_kind(body) == V_INST_BODY);

   mir_shape_t *shape = NULL;
   if (parent != NULL)
      shape = mir_get_shape(mc, parent);

   const bool package = vlog_flags(body) & VLOG_F_PACKAGE;

   ident_t qual = vlog_ident(body);
   mir_unit_t *mu = mir_unit_new(mc, qual, vlog_to_object(body),
                                 package ? MIR_UNIT_PACKAGE
                                 : MIR_UNIT_INSTANCE, shape);

   hash_t *map = hash_new(16);

   const int vhdl_ndecls = tree_decls(trans);
   const int vlog_ndecls = vlog_decls(body);

   for (int i = 0; i < vhdl_ndecls; i++) {
      tree_t t = tree_decl(trans, i);
      if (tree_kind(t) == T_VERILOG)
         hash_put(map, tree_vlog(t), t);
   }

   ident_t pkg_name = well_known(W_NVC_VERILOG);
   mir_value_t pkg = mir_build_package_init(mu, pkg_name, MIR_NULL_VALUE);

   mir_type_t t_net_value = mir_int_type(mu, 0, 255);
   mir_type_t t_resolution = mir_resolution_type(mu, t_net_value);

   ident_t var_name = ident_new("NVC.VERILOG.T_WIRE$resolution");
   mir_value_t resfn = mir_build_link_var(mu, pkg, var_name, t_resolution);

   vlog_gen_t g = {
      .mu  = mu,
      .mir = mc,
   };

   const int nports = vlog_ports(body);
   for (int i = 0; i < nports; i++) {
      vlog_node_t d = vlog_ref(vlog_port(body, i));
      assert(vlog_kind(d) == V_PORT_DECL);

      vlog_lower_port_decl(&g, d);
   }

   // The tables of the classes are used by the initial values
   for (int i = 0; i < vlog_ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) == V_CLASS_DECL && !(vlog_flags(d) & VLOG_F_TEMPLATE))
         vlog_add_class_table(&g, d);
   }

   for (int i = 0; i < vlog_ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);
      if (vlog_kind(d) == V_CLASS_DECL && !(vlog_flags(d) & VLOG_F_TEMPLATE))
         vlog_init_class_table(&g, d);
   }

   if (package)
      vlog_lower_package_vars(&g, body, map);

   for (int i = 0, hops; i < vlog_ndecls; i++) {
      vlog_node_t d = vlog_decl(body, i);

      switch (vlog_kind(d)) {
      case V_PORT_DECL:
         break;   // Translated above
      case V_NET_DECL:
         if (mir_is_null(mir_search_object(mu, d, &hops)))
            vlog_lower_net_decl(&g, d, hash_get(map, d), resfn);
         else
            assert(hops == 0); // Port

         if (vlog_has_value(d))
            vlog_lower_net_value(&g, d, hash_get(map, d));
         break;
      case V_VAR_DECL:
         if (mir_is_null(mir_search_object(mu, d, &hops)))
            vlog_lower_var_decl(&g, d, hash_get(map, d));
         else
            assert(hops == 0); // Port
         break;
      case V_GENVAR_DECL:
         vlog_lower_genvar_decl(&g, d);
         break;
      case V_LOCALPARAM:
      case V_SPECPARAM:
         break;  // Always inlined for now
      case V_FUNC_DECL:
         if ((vlog_flags(d) & VLOG_F_ABSTRACT) || !vlog_has_ident2(d))
            break;   // Pure method or let declaration
         else if (!package || (vlog_flags(d) & VLOG_F_METHOD))
            mir_defer(mc, ident_prefix(vlog_ident2(d), vlog_ident(d), '.'),
                      qual, MIR_UNIT_FUNCTION, vlog_lower_func_decl,
                      vlog_to_object(d));
         vlog_lower_static_storage(&g, d);
         break;
      case V_TASK_DECL:
         if (vlog_flags(d) & VLOG_F_ABSTRACT)
            break;
         else if (!package || (vlog_flags(d) & VLOG_F_METHOD))
            mir_defer(mc, ident_prefix(vlog_ident2(d), vlog_ident(d), '.'),
                      qual, MIR_UNIT_PROCEDURE, vlog_lower_task_decl,
                      vlog_to_object(d));
         vlog_lower_static_storage(&g, d);
         break;
      case V_CLASS_DECL:
         if (vlog_flags(d) & VLOG_F_TEMPLATE)
            break;
         mir_defer(mc, ident_prefix(vlog_ident2(d), vlog_ident(d), '.'), qual,
                   MIR_UNIT_PROTECTED, vlog_lower_class_decl,
                   vlog_to_object(d));
         break;
      case V_TYPE_DECL:
      case V_IMPORT_DECL:
      case V_EXPORT_DECL:
      case V_INTERFACE_PORT:
      case V_MODPORT:
      case V_ENUM_DECL:
      case V_STRUCT_DECL:
      case V_UNION_DECL:
         break;
      default:
         CANNOT_HANDLE(d);
      }
   }

   if (vlog_is_interface(body))
      vlog_lower_virtual_table(&g, body);

   vlog_lower_sdf_tables(&g, body);

   mir_value_t self = mir_build_context_upref(mu, 0);

   const int nstmts = tree_stmts(trans);
   for (int i = 0; i < nstmts; i++) {
      tree_t wrap = tree_stmt(trans, i);
      if (tree_kind(wrap) != T_VERILOG)
         continue;

      vlog_node_t s = tree_vlog(wrap);

      switch (vlog_kind(s)) {
      case V_FINAL:
      case V_ASSIGN:
      case V_INITIAL:
      case V_ALWAYS:
      case V_GATE_INST:
         {
            ident_t sym = ident_prefix(qual, vlog_ident(s), '.');
            mir_defer(mc, sym, qual, MIR_UNIT_PROCESS,
                      vlog_lower_deferred, vlog_to_object(s));

            mir_type_t t_offset = mir_offset_type(mu);
            mir_value_t args[] = { self };
            mir_value_t closure =
               mir_build_closure(mu, sym, t_offset, args, 1);
            mir_value_t locus = mir_build_debug_locus(mu, tree_to_object(wrap));

            mir_build_process_init(mu, closure, locus);
         }
         break;
      case V_UDP_TABLE:
         {
            ident_t sym = ident_prefix(qual, vlog_ident(s), '.');
            mir_defer(mc, sym, qual, MIR_UNIT_PROCESS,
                      vlog_lower_udp, vlog_to_object(body));

            mir_type_t t_offset = mir_offset_type(mu);
            mir_value_t args[] = { self };
            mir_value_t closure =
               mir_build_closure(mu, sym, t_offset, args, 1);
            mir_value_t locus = mir_build_debug_locus(mu, tree_to_object(wrap));

            mir_build_process_init(mu, closure, locus);
         }
         break;

      case V_TCHECK:
         {
            if (opt_get_int(OPT_NO_TCHECKS) == 1)
               break;

            mir_type_t t_offset = mir_offset_type(mu);

            // TODO: Put name of the t-check to vlog AST ?
            //       Name is retrieved at multiple places!
            ident_t name;
            switch (vlog_subkind(s)) {
            case V_TCHECK_SETUP:
               name = ident_uniq("$setup");
               break;
            case V_TCHECK_HOLD:
               name = ident_uniq("$hold");
               break;
            case V_TCHECK_RECOVERY:
               name = ident_uniq("$recovery");
               break;
            case V_TCHECK_REMOVAL:
               name = ident_uniq("$removal");
               break;
            case V_TCHECK_WIDTH:
               name = ident_uniq("$width");
               break;
            case V_TCHECK_PERIOD:
               name = ident_uniq("$period");
               break;
            case V_TCHECK_SKEW:
               name = ident_uniq("$skew");
               break;
            default:
               should_not_reach_here();
               break;
            }

            ident_t sym = ident_prefix(qual, name, '.');
            mir_defer(mc, sym, qual, MIR_UNIT_PROCESS,
                     vlog_lower_deferred, vlog_to_object(s));

            mir_value_t self = mir_build_context_upref(mu, 0);
            mir_value_t args[] = { self };
            mir_value_t closure = mir_build_closure(mu, sym, t_offset, args, 1);
            mir_value_t locus = mir_build_debug_locus(mu, tree_to_object(wrap));

            mir_build_process_init(mu, closure, locus);
         }
         break;

      default:
         break;
      }
   }

   mir_build_return(mu, MIR_NULL_VALUE);

   vlog_lower_cleanup(&g);

   hash_free(map);

   mir_optimise(mu, MIR_PASS_O1);
   mir_put_unit(mc, mu);
}

void vlog_lower_block(mir_context_t *mc, ident_t parent, tree_t b)
{
   tree_t hier = tree_decl(b, 0);
   assert(tree_kind(hier) == T_HIER);

   mir_shape_t *shape = NULL;
   if (parent != NULL)
      shape = mir_get_shape(mc, parent);

   ident_t qual = tree_ident(hier);
   mir_unit_t *mu = mir_unit_new(mc, qual, tree_to_object(b),
                                 MIR_UNIT_FUNCTION, shape);

   mir_value_t context = MIR_NULL_VALUE;
   if (shape != NULL) {
      mir_type_t t_context = mir_context_type(mu, parent);
      context = mir_add_param(mu, t_context, MIR_NULL_STAMP,
                              ident_new("context"));
   }

   tree_t wrap = tree_ref(hier);
   assert(tree_kind(wrap) == T_VERILOG);

   vlog_node_t body = tree_vlog(wrap);
   const vlog_kind_t body_kind = vlog_kind(body);
   assert(body_kind == V_INST_BODY || body_kind == V_GEN_BLOCK);

   vlog_gen_t g = {
      .mu  = mu,
      .mir = mc,
   };

   hash_t *map = hash_new(16);

   const int vhdl_ndecls = tree_decls(b);
   const int vlog_ndecls = vlog_decls(body);

   for (int i = 1, pos = 0; i < vhdl_ndecls; i++) {
      tree_t t = tree_decl(b, i);
      if (vlog_kind(tree_vlog(t)) == V_PORT_MAP)
         continue;

      ident_t id = tree_ident(t);
      for (; pos < vlog_ndecls; pos++) {
         vlog_node_t v = vlog_decl(body, pos);
         const vlog_kind_t kind = vlog_kind(v);
         if (kind == V_PORT_DECL || kind == V_IMPORT_DECL
             || kind == V_INTERFACE_PORT || kind == V_MODPORT)
            continue;
         else if (vlog_ident(v) == id) {
            hash_put(map, v, t);
            break;
         }
      }

      if (pos == vlog_ndecls)
         fatal_trace("missing VHDL signal for %s", istr(id));
   }

   const int vhdl_nports = tree_ports(b);
   const int vlog_nports = body_kind == V_INST_BODY ? vlog_ports(body) : 0;

   for (int i = 0; i < vhdl_nports; i++)
      hash_put(map, vlog_ref(vlog_ref(vlog_port(body, i))), tree_port(b, i));

   ident_t pkg_name = well_known(W_NVC_VERILOG);
   mir_value_t pkg = mir_build_package_init(mu, pkg_name, MIR_NULL_VALUE);

   mir_type_t t_net_value = mir_int_type(mu, 0, 255);
   mir_type_t t_resolution = mir_resolution_type(mu, t_net_value);
   mir_type_t t_offset = mir_offset_type(mu);

   ident_t var_name = ident_new("NVC.VERILOG.T_WIRE$resolution");
   mir_value_t resfn = mir_build_link_var(mu, pkg, var_name, t_resolution);

   for (int i = 1; i < vhdl_ndecls; i++) {
      tree_t t = tree_decl(b, i);
      assert(tree_kind(t) == T_VERILOG);

      vlog_node_t v = tree_vlog(t);
      if (vlog_kind(v) != V_PORT_MAP)
         continue;

      vlog_node_t port = vlog_ref(v);
      assert(vlog_kind(port) == V_PORT_DECL);

      vlog_node_t value = vlog_value(v);
      if (vlog_is_string(vlog_ref(port)) != vlog_is_string(value)
          && (vlog_kind(value) != V_STRING
              || vlog_subkind(port) != V_PORT_INPUT))
         fatal_at(vlog_loc(value), "the type of port %pQ is not compatible "
                  "with this expression as only one of these is a string",
                  vlog_ident(port));

      switch (vlog_kind(value)) {
      case V_REF:
      case V_BIT_SELECT:
      case V_PART_SELECT:
         {
            if (vlog_has_delay(v))
               break;   // Output of a primitive
            else if (vlog_subkind(port) == V_PORT_OUTPUT
                     && vlog_has_path_delay(value))
               break;   // Must have a driver for the delay
            else if (vlog_is_event_type(port))
               ;   // Must be triggered in both modules
            else if (vlog_is_pulled_net(vlog_ref(port)) && !vlog_is_net(value))
               break;   // Pull driver cannot be added to a variable
            else if ((vlog_subkind(port) == V_PORT_INPUT
                      || vlog_subkind(port) == V_PORT_INOUT)
                     && !vlog_is_net(value))
               break;   // Port net is separate from the variable
            else if (vlog_is_sdf_port(port)
                     && (vlog_subkind(port) == V_PORT_INPUT
                         || (body_kind == V_INST_BODY
                             && vlog_has_instances(body)
                             && vlog_is_net(value))))
               break;   // Port may have an interconnect delay

            vlog_select_t lvalue = vlog_lower_select(&g, vlog_value(v));
            const type_info_t *ti = vlog_decl_info(&g, port);
            if (!mir_is_signal(mu, lvalue.obj))
               break;    // Port tied to constant
            else if (lvalue.size != ti->size)
               break;
            else if (mir_get_class(mu, lvalue.type)
                     != mir_get_class(mu, ti->type)
                     || vlog_is_twostate(&g, value) != ti->twostate)
               break;    // Convert between two-state and four-state
            else if (vlog_is_event_type(port))
               ;   // As above
            else if (vlog_subkind(port) == V_PORT_OUTPUT
                     && !vlog_is_net(value) && vlog_is_net(port))
               break;    // Variable is assigned from the resolved net
            else if (vlog_subkind(port) == V_PORT_OUTPUT
                     && vlog_is_net(value) && !vlog_is_net(port))
               break;    // Net has a driver with the value of the variable

            // Cannot collapse port if select not in range
            int64_t count_const;
            if (!mir_get_const(mu, lvalue.count, &count_const))
               break;
            else if (count_const != lvalue.size)
               break;

            mir_value_t nets =
               mir_build_array_ref(mu, lvalue.obj, lvalue.dst_offset);

            mir_put_object(mu, port, nets);

            if (vlog_is_wired_net(vlog_ref(port))
                && vlog_kind(value) == V_REF && vlog_is_net(value)
                && !vlog_is_wired_net(value)) {
               // The wired net dominates when it is connected to a wire,
               // see 1800-2023 section 23.3.3.7
               mir_value_t resfn = vlog_wired_resolution(&g, vlog_ref(port));
               mir_build_resolve_signal(mu, lvalue.obj, resfn);
            }

            // The port shares the signal of the net it is connected to:
            // make it visible under its own name in this instance (the
            // shell, VHPI and the wave dumper find it as an alias, as for
            // collapsed VHDL ports).
            tree_t where = hash_get(map, vlog_ref(port));
            if (where != NULL) {
               mir_value_t locus =
                  mir_build_debug_locus(mu, tree_to_object(where));
               mir_build_alias_signal(mu, nets, locus);
            }
         }
         continue;
      default:
         break;
      }

      if (vlog_is_event_type(port))
         fatal_at(vlog_loc(value), "sorry, this kind of expression cannot be "
                  "connected to port %pQ which has event type",
                  vlog_ident(port));

      vlog_node_t d = vlog_ref(port);
      switch (vlog_kind(d)) {
      case V_NET_DECL:
         vlog_lower_net_decl(&g, d, hash_get(map, d), resfn);
         break;
      case V_VAR_DECL:
         vlog_lower_var_decl(&g, d, hash_get(map, d));
         break;
      default:
         should_not_reach_here();
      }

      int hops;
      mir_value_t var = mir_search_object(mu, d, &hops);
      assert(!mir_is_null(var));
      assert(hops == 0);

      mir_value_t nets = mir_build_load(mu, var);
      mir_put_object(mu, port, nets);

      ident_t sym = ident_prefix(qual, vlog_ident(port), '@');
      mir_defer(mc, sym, parent, MIR_UNIT_PROCESS,
                vlog_lower_deferred, vlog_to_object(v));

      mir_value_t args[] = { context, nets };
      mir_value_t closure = mir_build_closure(mu, sym, MIR_NULL_TYPE,
                                              args, ARRAY_LEN(args));
      mir_value_t locus = mir_build_debug_locus(mu, tree_to_object(t));

      mir_build_process_init(mu, closure, locus);
   }

   for (int i = 0; i < vlog_nports; i++) {
      vlog_node_t ref = vlog_port(body, i);
      assert(vlog_kind(ref) == V_REF);

      vlog_node_t port = vlog_ref(ref);
      assert(vlog_kind(port) == V_PORT_DECL);

      vlog_node_t d = vlog_ref(port);

      // The enclosing instance has the same port in a recursive module
      int hops;
      mir_value_t var = mir_search_object(mu, port, &hops);
      if (mir_is_null(var) || hops > 0) {
         switch (vlog_kind(d)) {
         case V_NET_DECL:
            vlog_lower_net_decl(&g, d, hash_get(map, d), resfn);
            break;
         case V_VAR_DECL:
            vlog_lower_var_decl(&g, d, hash_get(map, d));
            break;
         default:
            should_not_reach_here();
         }

         int hops;
         mir_value_t var = mir_search_object(mu, d, &hops);
         assert(!mir_is_null(var));
         assert(hops == 0);

         mir_value_t nets = mir_build_load(mu, var);
         mir_put_object(mu, port, nets);
      }
      else if (vlog_kind(d) == V_VAR_DECL && vlog_has_value(d)) {
         const type_info_t *ti = vlog_decl_info(&g, d);
         mir_value_t init = vlog_lower_as_object(&g, vlog_value(d), ti);

         if (mir_is_vector(mu, init)) {
            mir_value_t tmp = MIR_NULL_VALUE;
            if (ti->size > 1) {
               mir_type_t t_array = mir_carray_type(mu, ti->size, ti->unpacked);
               tmp = vlog_get_temp(&g, t_array);
            }

            init = mir_build_unpack(mu, init, 0, tmp);
         }

         mir_value_t count = mir_const(mu, t_offset, ti->size);
         mir_build_map_const(mu, init, var, count);
      }
   }

   mir_value_t *args LOCAL =
      xmalloc_array(vlog_nports + 1, sizeof(mir_value_t));

   if (mir_is_null(context))
      args[0] = mir_build_null(mu, mir_context_type(mu, qual));
   else
      args[0] = context;

   for (int i = 0; i < vlog_nports; i++) {
      vlog_node_t ref = vlog_port(body, i);
      assert(vlog_kind(ref) == V_REF);

      vlog_node_t port = vlog_ref(ref);
      assert(vlog_kind(port) == V_PORT_DECL);

      int hops;
      mir_value_t nets = mir_search_object(mu, port, &hops);
      if (mir_is_null(nets)) {
         mir_dump(mu);
         fatal_trace("missing variable for port %pi", vlog_ident(port));
      }
      assert(hops == 0);

      args[i + 1] = nets;
   }

   mir_value_t inst;
   if (body_kind == V_INST_BODY && (vlog_flags(body) & VLOG_F_PACKAGE))
      inst = mir_build_package_init(mu, vlog_ident(body), MIR_NULL_VALUE);
   else
      inst = mir_build_instance_init(mu, vlog_ident(body), args,
                                     vlog_nports + 1);

   mir_set_result(mu, mir_get_type(mu, inst));

   mir_type_t t_bool = mir_bool_type(mu);

   for (int i = 0; i < vlog_nports; i++) {
      vlog_node_t ref = vlog_port(body, i);
      assert(vlog_kind(ref) == V_REF);

      vlog_node_t port = vlog_ref(ref);
      assert(vlog_kind(port) == V_PORT_DECL);

      if (i >= vhdl_nports)
         continue;   // Port conversion only for mixed instantiation

      int hops;
      mir_value_t src = mir_search_object(mu, port, &hops);
      assert(!mir_is_null(src));
      assert(hops == 0);
      assert(src.tag == MIR_TAG_NODE);

      mir_value_t count = mir_const(mu, t_offset, vlog_size(vlog_type(port)));

      tree_t map = tree_param(b, i);
      tree_t value = tree_value(map), actual = value;

      mir_value_t src_nets = src, src_count = count;

      if (tree_kind(value) == T_CONV_FUNC)
         actual = tree_value(value);

      assert(tree_kind(actual) == T_REF);

      tree_t vhdl_port = tree_ref(actual);
      assert(tree_kind(vhdl_port) == T_PORT_DECL);

      int nth = mir_find_slot(shape, tree_ident(vhdl_port));
      assert(nth >= 0);

      mir_value_t upref = mir_build_var_upref(mu, 1, nth);
      mir_value_t dst = mir_build_load(mu, upref), dst_nets = dst;

      type_t vhdl_type = tree_type(vhdl_port);
      assert(dimension_of(vhdl_type) == 1);

      mir_value_t dst_count;
      if (mir_is(mu, dst, MIR_TYPE_UARRAY)) {
         dst_count = mir_build_uarray_len(mu, dst, 0);
         dst_nets = mir_build_unwrap(mu, dst);
      }
      else if (type_is_array(vhdl_type)) {
         int64_t cval;
         if (!folded_length(range_of(vhdl_type, 0), &cval))
            should_not_reach_here();

         dst_count = mir_const(mu, t_offset, cval);

         mir_dim_t dims[] = {
            { .left = mir_const(mu, t_offset, 1),
              .right = dst_count,
              .dir = mir_const(mu, t_bool, RANGE_TO)
            },
         };
         dst = mir_build_wrap(mu, dst_nets, dims, 1);
      }
      else if (type_is_scalar(vhdl_type))
         dst_count = mir_const(mu, t_offset, 1);
      else
         should_not_reach_here();

      type_t vlog_type = tree_type(tree_port(b, i));
      assert(dimension_of(vlog_type) == 1);

      if (type_is_array(vlog_type)) {
         mir_dim_t dims[] = {
            { .left = mir_const(mu, t_offset, 1),
              .right = src_count,
              .dir = mir_const(mu, t_bool, RANGE_TO)
            },
         };
         src = mir_build_wrap(mu, src_nets, dims, 1);
      }

      if (tree_kind(value) == T_CONV_FUNC) {
         ident_t sym = ident_sprintf("%s.%s$verilog_convert_in",
                                     istr(qual), istr(vlog_ident(port)));
         mir_defer(mc, sym, vlog_ident(body), MIR_UNIT_PROCESS,
                   vlog_lower_convert_in, tree_to_object(map));

         mir_value_t args[] = { inst, dst, src };
         mir_value_t closure = mir_build_closure(mu, sym, t_offset,
                                                 args, ARRAY_LEN(args));
         mir_value_t locus = mir_build_debug_locus(mu, tree_to_object(map));
         mir_build_process_init(mu, closure, locus);
      }

      if (tree_subkind(map) == P_NAMED) {
         tree_t name = tree_name(map);
         if (tree_kind(name) == T_CONV_FUNC) {
            ident_t sym = ident_sprintf("%s.%s$verilog_convert_out",
                                        istr(qual), istr(vlog_ident(port)));
            mir_defer(mc, sym, vlog_ident(body), MIR_UNIT_PROCESS,
                      vlog_lower_convert_out, tree_to_object(map));

            mir_value_t args[] = { inst, src, dst };
            mir_value_t closure = mir_build_closure(mu, sym, t_offset,
                                                    args, ARRAY_LEN(args));
            mir_value_t locus = mir_build_debug_locus(mu, tree_to_object(map));
            mir_build_process_init(mu, closure, locus);
         }
      }

      mir_value_t locus = mir_build_debug_locus(mu, tree_to_object(map));
      mir_build_length_check(mu, src_count, dst_count, locus, MIR_NULL_VALUE);
   }

   mir_build_return(mu, inst);

   vlog_lower_cleanup(&g);

   hash_free(map);

   mir_optimise(mu, MIR_PASS_O1);
   mir_put_unit(mc, mu);
}

mir_unit_t *vlog_lower_thunk(mir_context_t *mc, ident_t parent, vlog_node_t v)
{
   mir_shape_t *shape = parent != NULL ? mir_get_shape(mc, parent) : NULL;
   mir_unit_t *mu = mir_unit_new(mc, NULL, vlog_to_object(v), MIR_UNIT_THUNK,
                                 shape);

   vlog_gen_t g = {
      .mu = mu,
   };

   gen_stack_t gs = {};

   switch (vlog_kind(v)) {
   case V_FOR_INIT:
      assert(vlog_decls(v) == 0);   // TODO
      // Fall-through
   case V_FOR_STEP:
      vlog_lower_stmts(&g, v, &gs);
      mir_build_return(mu, MIR_NULL_VALUE);
      break;
   case V_LOCALPARAM:
      {
         vlog_node_t dt = vlog_type(v);
         if (is_implicit_data_type(dt) && vlog_ranges(dt) == 0) {
            // TODO: better to set null type?
            mir_value_t value = vlog_lower_rvalue(&g, vlog_value(v));

            mir_set_result(mu, mir_get_type(mu, value));
            mir_build_return(mu, value);
         }
         else {
            const type_info_t *ti = vlog_type_info(&g, dt);
            mir_value_t value = vlog_lower_as_object(&g, vlog_value(v), ti);

            mir_set_result(mu, ti->type);
            mir_build_return(mu, value);
         }
      }
      break;
   default:
      {
         mir_value_t value = vlog_lower_rvalue(&g, v);
         mir_set_result(mu, mir_get_type(mu, value));
         mir_build_return(mu, value);
      }
      break;
   }

   mir_optimise(mu, MIR_PASS_O0);

   vlog_lower_cleanup(&g);
   return mu;
}
