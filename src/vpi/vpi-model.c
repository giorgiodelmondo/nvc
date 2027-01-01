//
//  Copyright (C) 2024  Nick Gasson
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
#include "jit/jit-ffi.h"
#include "jit/jit-priv.h"
#include "jit/jit.h"
#include "option.h"
#include "rt/fileio.h"
#include "rt/model.h"
#include "rt/mspace.h"
#include "rt/structs.h"
#include "rt/vstring.h"
#include "vlog/vlog-defs.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-util.h"
#include "vpi/vpi-macros.h"
#include "vpi/vpi-model.h"
#include "vpi/vpi-priv.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
   PLI_INT32 type;
   loc_t     loc;
} c_vpiObject;

typedef struct {
   c_vpiObject object;
   uint32_t    refcount;
} c_refcounted;

typedef struct {
   unsigned      count;
   unsigned      limit;
   c_vpiObject **items;
} vpiObjectList;

typedef A(vpiHandle) vpiHandleList;

typedef struct {
   unsigned   slot;      // Index of the first of three argument slots
   uint64_t  *output;    // Value and unknown bits written by the call
   unsigned   nwords;
   bool       written;
   double     real;
} c_tfArg;

typedef void (*vpiLazyFn)(c_vpiObject *);

typedef struct {
   vpiLazyFn     fn;
   vpiObjectList list;
} vpiLazyList;

typedef struct {
   c_refcounted     refcounted;
   ident_t          name;
   s_vpi_systf_data systf;
} c_callback;

DEF_CLASS(callback, vpiCallback, refcounted.object);

typedef struct {
   c_vpiObject   object;
   vpiObjectList args;
   vlog_node_t   where;
   unsigned      nslots;
   const char   *blocks;    // Path to the call inside the module
} c_tfCall;

typedef struct {
   c_tfCall    tfcall;
   c_callback *callback;
   vpiHandle   handle;
} c_sysTfCall;

typedef struct {
   c_sysTfCall systfcall;
} c_sysTaskCall;

DEF_CLASS(sysTaskCall, vpiSysTaskCall, systfcall.tfcall.object);

typedef struct {
   c_sysTfCall systfcall;
} c_sysFuncCall;

DEF_CLASS(sysFuncCall, vpiSysFuncCall, systfcall.tfcall.object);

typedef struct {
   c_vpiObject object;
   vlog_node_t where;
   unsigned    argpos;
} c_expr;

typedef struct {
   c_expr    expr;
   PLI_INT32 subtype;
   PLI_INT32 size;
} c_constant;

DEF_CLASS(constant, vpiConstant, expr.object);

typedef struct {
   c_expr    expr;
   PLI_INT32 subtype;
   c_tfArg   arg;
   bool      is_signed;
} c_operation;

DEF_CLASS(operation, vpiOperation, expr.object);

typedef struct {
   c_refcounted   refcounted;
   vpiObjectList *list;
   uint32_t       pos;
} c_iterator;

DEF_CLASS(iterator, vpiIterator, refcounted.object);

typedef struct {
   c_vpiObject  object;
   vlog_node_t  where;
   c_tfArg     *arg;
   c_tfArg      own;
} c_abstractDecl;

typedef struct {
   c_abstractDecl decl;
   PLI_UINT32     size;
} c_net;

DEF_CLASS(net, vpiNet, decl.object);

typedef struct {
   c_abstractDecl decl;
   PLI_UINT32     size;
   PLI_UINT32     offset;
} c_reg;

DEF_CLASS(reg, vpiReg, decl.object);

typedef struct {
   c_abstractDecl decl;
   vpiLazyList    elems;
   c_vpiObject   *left;
   c_vpiObject   *right;
} c_regArray;

DEF_CLASS(regArray, vpiRegArray, decl.object);

#define HANDLE_BITS      (sizeof(vpiHandle) * 8)
#define HANDLE_MAX_INDEX ((UINT64_C(1) << (HANDLE_BITS / 2)) - 1)

typedef enum {
   HANDLE_USER,
   HANDLE_INTERNAL,
} handle_kind_t;

typedef struct {
   c_vpiObject  *obj;
   handle_kind_t kind;
   uint32_t      generation;
} handle_slot_t;

STATIC_ASSERT(sizeof(handle_slot_t) <= 16);

typedef struct _deferred_call deferred_call_t;

struct _deferred_call {
   deferred_call_t *next;
   c_sysTfCall     *call;
   vpi_defer_t      kind;
   rt_scope_t      *scope;
   jit_scalar_t    *inputs;    // Arguments evaluated by the first call
   text_buf_t      *last;      // Values last printed by a monitor
   ffi_closure_t    closure;   // Must be last
};

typedef struct _vpi_context {
   shash_t       *strtab;
   rt_model_t    *model;
   hash_t        *objcache;
   tree_t         top;
   jit_t         *jit;
   handle_slot_t *handles;
   unsigned       num_handles;
   unsigned       free_hint;
   vpiHandleList  systasks;
   vpiObjectList  syscalls;
   hash_t        *outputs;
   c_sysTfCall   *call;
   jit_scalar_t  *args;        // Result of the current call
   const jit_scalar_t *inputs;       // Arguments of the current call
   jit_scalar_t  *spill;
   unsigned       spill_size;
   bool           returned;
   tlab_t        *tlab;
   text_buf_t    *valuestr;
   mem_pool_t    *pool;
   vpiObjectList  recycle;
   int64_t        precision;   // Simulation time precision in fs
   int            nplusargs;
   char         **plusargs;
   deferred_call_t *strobes;
   deferred_call_t *monitors;
   deferred_call_t *deferred;  // Making its second call
   bool           monitor_off;
   bool           monitor_now;    // Print even if nothing changed
   bool           monitor_event;  // Will be called at end of time step
   bool           stopped;        // A call stopped the simulation
} vpi_context_t;

static c_vpiObject *build_expr(vlog_node_t v);
static void vpi_lazy_elems(c_vpiObject *obj);
static c_refcounted *is_refcounted(c_vpiObject *obj);

static vpi_context_t *global_context = NULL;   // TODO: thread local

static inline vpi_context_t *vpi_context(void)
{
   assert(global_context != NULL);
   return global_context;
}

static rt_model_t *vpi_get_model(vpi_context_t *c);

static int time_exponent(int64_t fs)
{
   // Convert a time in femtoseconds to a power of ten seconds
   int exp = -15;
   for (; fs >= 10; fs /= 10)
      exp++;
   return exp;
}

static void scan_time_precision(tree_t scope, int64_t *precision)
{
   const int ndecls = tree_decls(scope);
   if (tree_kind(scope) == T_BLOCK && ndecls > 0) {
      tree_t hier = tree_decl(scope, 0);
      if (tree_kind(hier) == T_HIER) {
         tree_t wrap = tree_ref(hier);
         if (tree_kind(wrap) == T_VERILOG) {
            vlog_node_t v = tree_vlog(wrap);
            if (vlog_kind(v) == V_INST_BODY) {
               // Zero if the module has no `timescale directive
               const int64_t p = vlog_ival(v);
               if (p > 0 && p < *precision)
                  *precision = p;
            }
         }
      }
   }

   const int nstmts = tree_stmts(scope);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(scope, i);
      if (tree_kind(s) == T_BLOCK)
         scan_time_precision(s, precision);
   }
}

static int64_t simulation_precision(vpi_context_t *c)
{
   // The smallest time precision of all modules in the design

   if (c->precision == 0) {
      int64_t precision = INT64_MAX;
      scan_time_precision(root_scope(vpi_get_model(c))->where, &precision);

      c->precision = (precision == INT64_MAX) ? 1 : precision;
   }

   return c->precision;
}

static handle_slot_t *decode_handle(vpi_context_t *c, vpiHandle handle)
{
   const uintptr_t bits = (uintptr_t)handle;
   const uint32_t index = bits & HANDLE_MAX_INDEX;
   const uint32_t generation = bits >> HANDLE_BITS/2;

   if (handle == NULL || index >= c->num_handles)
      return NULL;

   handle_slot_t *slot = &(c->handles[index]);
   if (slot->obj == NULL)
      return NULL;
   else if (slot->generation != generation)
      return NULL;   // Use-after-free

   return slot;
}

static inline vpiHandle encode_handle(handle_slot_t *slot, uint32_t index)
{
   const uintptr_t bits = (uintptr_t)slot->generation << HANDLE_BITS/2 | index;
   return (vpiHandle)bits;
}

static vpiHandle handle_for(c_vpiObject *obj, handle_kind_t kind)
{
   assert(obj != NULL);

   vpi_context_t *c = vpi_context();

   uint32_t index = c->free_hint;
   if (index >= c->num_handles || c->handles[index].obj != NULL) {
      for (index = 0; index < c->num_handles; index++) {
         if (c->handles[index].obj == NULL
             && c->handles[index].generation < HANDLE_MAX_INDEX)
            break;
      }
   }

   if (unlikely(index > HANDLE_MAX_INDEX)) {
      vpi_error(vpiSystem, NULL, "too many active handles");
      return NULL;
   }
   else if (index == c->num_handles) {
      const int new_size = MAX(c->num_handles * 2, 128);
      c->handles = xrealloc_array(c->handles, new_size, sizeof(handle_slot_t));
      c->num_handles = new_size;

      for (int i = index; i < new_size; i++) {
         c->handles[i].obj = NULL;
         c->handles[i].generation = 1;
      }
   }

   handle_slot_t *slot = &(c->handles[index]);
   slot->obj  = obj;
   slot->kind = kind;

   c->free_hint = index + 1;

   c_refcounted *rc = is_refcounted(obj);
   if (rc != NULL)
      rc->refcount++;

   return encode_handle(slot, index);
}

static inline vpiHandle user_handle_for(c_vpiObject *obj)
{
   return handle_for(obj, HANDLE_USER);
}

static inline vpiHandle internal_handle_for(c_vpiObject *obj)
{
   return handle_for(obj, HANDLE_INTERNAL);
}

static void drop_handle(vpi_context_t *c, vpiHandle handle)
{
   handle_slot_t *slot = decode_handle(c, handle);
   if (slot == NULL)
      return;

   c_vpiObject *obj = slot->obj;
   slot->obj = NULL;
   slot->generation++;

   c->free_hint = slot - c->handles;

   c_refcounted *rc = is_refcounted(obj);
   if (rc != NULL) {
      assert(rc->refcount > 0);
      if (--(rc->refcount) == 0)
         APUSH(c->recycle, obj);
   }
}

static inline c_vpiObject *from_handle(vpiHandle handle)
{
   handle_slot_t *slot = decode_handle(vpi_context(), handle);
   if (likely(slot != NULL))
      return slot->obj;

   vpi_error(vpiSystem, NULL, "invalid handle %p", handle);
   return NULL;
}

static c_refcounted *is_refcounted(c_vpiObject *obj)
{
   switch (obj->type) {
   case vpiCallback:
   case vpiIterator:
      return container_of(obj, c_refcounted, object);
   default:
      return NULL;
   }
}

static c_tfCall *is_tfCall(c_vpiObject *obj)
{
   switch (obj->type) {
   case vpiSysTaskCall:
   case vpiSysFuncCall:
      return container_of(obj, c_tfCall, object);
   default:
      return NULL;
   }
}

static c_sysTfCall *is_sysTfCall(c_vpiObject *obj)
{
   switch (obj->type) {
   case vpiSysTaskCall:
   case vpiSysFuncCall:
      return container_of(obj, c_sysTfCall, tfcall.object);
   default:
      return NULL;
   }
}

static c_abstractDecl *is_abstractDecl(c_vpiObject *obj)
{
   switch (obj->type) {
   case vpiReg:
   case vpiRegArray:
   case vpiNet:
      return container_of(obj, c_abstractDecl, object);
   default:
      return NULL;
   }
}

static c_tfArg *get_tfArg(c_vpiObject *obj)
{
   c_abstractDecl *decl = is_abstractDecl(obj);
   if (decl != NULL)
      return decl->arg;

   c_operation *op = is_operation(obj);
   if (op != NULL && op->arg.slot > 0)
      return &(op->arg);

   return NULL;
}

static const jit_scalar_t *get_input(vpi_context_t *c, c_tfArg *arg)
{
   if (arg == NULL || arg->slot == 0 || c->inputs == NULL)
      return NULL;

   return c->inputs + arg->slot;
}

static const char *handle_pp(vpiHandle handle)
{
   static __thread text_buf_t *tb = NULL;

   if (handle == NULL)
      return "NULL";

   if (tb == NULL)
      tb = tb_new();
   else
      tb_rewind(tb);

   tb_printf(tb, "%p:{", handle);

   handle_slot_t *slot = decode_handle(vpi_context(), handle);
   if (slot == NULL)
      tb_cat(tb, "INVALID");
   else {
      c_vpiObject *obj = slot->obj;
      tb_cat(tb, vpi_type_str(obj->type));

      c_operation *op = is_operation(obj);
      if (op != NULL)
         tb_printf(tb, " OpType=%s", vpi_op_type_str(op->subtype));
   }

   tb_append(tb, '}');

   return tb_get(tb);
}

static void *new_object(size_t size, PLI_INT32 type)
{
   assert(size >= sizeof(c_vpiObject));

   c_vpiObject *obj = pool_calloc(vpi_context()->pool, size);
   obj->type = type;
   obj->loc  = LOC_INVALID;

   return obj;
}

static void *recycle_object(size_t size, PLI_INT32 type)
{
   vpi_context_t *c = vpi_context();

   for (int i = 0; i < c->recycle.count; i++) {
      c_vpiObject *obj = c->recycle.items[i];
      if (obj->type == type) {
         for (int j = i; j < c->recycle.count - 1; j++)
            c->recycle.items[j] = c->recycle.items[j + 1];
         ATRIM(c->recycle, c->recycle.count - 1);

         memset(obj, '\0', size);
         obj->type = type;
         obj->loc  = LOC_INVALID;

         return obj;
      }
   }

   return new_object(size, type);
}

static void vpi_list_reserve(vpiObjectList *list, unsigned num)
{
   if (list->limit >= num)
      return;

   assert(list->count == 0);
   assert(list->items == NULL);

   mem_pool_t *mp = vpi_context()->pool;

   list->limit = num;
   list->items = pool_malloc_array(mp, num, sizeof(c_vpiObject *));
}

static inline void vpi_list_add(vpiObjectList *list, c_vpiObject *obj)
{
   assert(list->count < list->limit);
   list->items[list->count++] = obj;
}

static vpiObjectList *expand_lazy_list(c_vpiObject *obj, vpiLazyList *lazy)
{
   vpiLazyFn fn = lazy->fn;
   if (fn != NULL) {
      lazy->fn = NULL;   // Avoid infinite recursion
      (*fn)(obj);
   }

   return &(lazy->list);
}

static void init_expr(c_expr *expr, vlog_node_t v)
{
   expr->where = v;
}

static void init_tfCall(c_tfCall *call, vlog_node_t v)
{
   call->where = v;

   const int nparams = vlog_params(v);
   vpi_list_reserve(&(call->args), nparams);

   // The debug locus is passed before the first argument
   call->nslots = 1 + VPI_ARG_FIRST;

   if (vpi_get_defer(vlog_ident(v)) != VPI_DEFER_NONE)
      call->nslots += 3;

   vpi_context_t *c = vpi_context();

   for (int i = 0; i < nparams; i++) {
      vlog_node_t p = vlog_param(v, i);
      c_vpiObject *obj = build_expr(p);
      vpi_list_add(&(call->args), obj);

      c_tfArg *arg;
      c_operation *op = is_operation(obj);
      if (op != NULL && op->subtype != vpiNullOp)
         arg = &(op->arg);
      else if ((arg = get_tfArg(obj)) == NULL)
         continue;

      arg->slot = call->nslots;
      call->nslots += 3;

      hash_put(c->outputs, p, arg);
   }
}

static void init_sysTfCall(c_sysTfCall *call, vlog_node_t v,
                           c_callback *callback)
{
   init_tfCall(&call->tfcall, v);
   call->callback = callback;

   vpi_context_t *c = vpi_context();
   APUSH(c->syscalls, &(call->tfcall.object));
}

static void init_abstractDecl(c_abstractDecl *decl, vlog_node_t v)
{
   decl->object.loc = *vlog_loc(v);
   decl->where = v;
   decl->arg = &(decl->own);
}

static c_vpiObject *build_net(vlog_node_t v)
{
   c_net *net = new_object(sizeof(c_net), vpiNet);
   init_abstractDecl(&(net->decl), v);
   net->size = vlog_size(vlog_type(v));

   return &(net->decl.object);
}

static c_vpiObject *build_reg(vlog_node_t v)
{
   const int nranges = vlog_ranges(v);
   if (nranges > 0) {
      vlog_node_t d0 = vlog_range(v, 0);
      assert(vlog_subkind(d0) != V_DIM_PACKED);

      c_regArray *arr = new_object(sizeof(c_regArray), vpiRegArray);
      init_abstractDecl(&(arr->decl), v);
      arr->elems.fn = vpi_lazy_elems;

      if (vlog_subkind(d0) == V_DIM_UNPACKED) {
         arr->left = build_expr(vlog_left(d0));
         arr->right = build_expr(vlog_right(d0));
      }

      return &(arr->decl.object);
   }
   else {
      c_reg *reg = new_object(sizeof(c_reg), vpiReg);
      init_abstractDecl(&(reg->decl), v);
      reg->size = vlog_size(vlog_type(v));
      reg->offset = 0;

      return &(reg->decl.object);
   }
}

static c_constant *build_constant(vlog_node_t v)
{
   c_constant *con = new_object(sizeof(c_constant), vpiConstant);
   init_expr(&con->expr, v);

   switch (vlog_kind(v)) {
   case V_STRING:
      con->subtype = vpiStringConst;
      con->size = number_width(vlog_number(v));
      assert(con->size % 8 == 0);
      break;
   case V_NUMBER:
      con->subtype = vpiBinaryConst;
      con->size = number_width(vlog_number(v));
      break;
   case V_REAL:
      con->subtype = vpiRealConst;
      con->size = 64;
      break;
   default:
      should_not_reach_here();
   }

   return con;
}

static PLI_INT32 binary_op_type(vlog_binary_t kind)
{
   static const PLI_BYTE8 map[] = {
      [V_BINARY_OR] = vpiBitOrOp,
      [V_BINARY_AND] = vpiBitAndOp,
      [V_BINARY_PLUS] = vpiAddOp,
      [V_BINARY_MINUS] = vpiSubOp,
      [V_BINARY_TIMES] = vpiMultOp,
      [V_BINARY_DIVIDE] = vpiDivOp,
      [V_BINARY_MOD] = vpiModOp,
      [V_BINARY_LOG_EQ] = vpiEqOp,
      [V_BINARY_LOG_NEQ] = vpiNeqOp,
      [V_BINARY_CASE_EQ] = vpiCaseEqOp,
      [V_BINARY_CASE_NEQ] = vpiCaseNeqOp,
      [V_BINARY_LOG_OR] = vpiLogOrOp,
      [V_BINARY_LOG_AND] = vpiLogAndOp,
      [V_BINARY_SHIFT_LL] = vpiLShiftOp,
      [V_BINARY_SHIFT_RL] = vpiRShiftOp,
      [V_BINARY_SHIFT_LA] = vpiArithLShiftOp,
      [V_BINARY_SHIFT_RA] = vpiArithRShiftOp,
      [V_BINARY_LT] = vpiLtOp,
      [V_BINARY_GT] = vpiGtOp,
      [V_BINARY_LEQ] = vpiLeOp,
      [V_BINARY_GEQ] = vpiGeOp,
      [V_BINARY_EXP] = vpiPowerOp,
      [V_BINARY_XOR] = vpiBitXorOp,
      [V_BINARY_XNOR] = vpiBitXNorOp,
   };
   return kind < ARRAY_LEN(map) ? map[kind] : 0;
}

static PLI_INT32 unary_op_type(vlog_unary_t kind)
{
   static const PLI_BYTE8 map[] = {
      [V_UNARY_BITNEG] = vpiBitNegOp,
      [V_UNARY_NOT] = vpiNotOp,
      [V_UNARY_NEG] = vpiMinusOp,
      [V_UNARY_IDENTITY] = vpiPlusOp,
      [V_UNARY_AND] = vpiUnaryAndOp,
      [V_UNARY_OR] = vpiUnaryOrOp,
      [V_UNARY_XOR] = vpiUnaryXorOp,
      [V_UNARY_NAND] = vpiUnaryNandOp,
      [V_UNARY_NOR] = vpiUnaryNorOp,
      [V_UNARY_XNOR] = vpiUnaryXNorOp,
   };
   return kind < ARRAY_LEN(map) ? map[kind] : 0;
}

static c_operation *build_operation(vlog_node_t v)
{
   c_operation *op = new_object(sizeof(c_operation), vpiOperation);
   init_expr(&op->expr, v);
   op->is_signed = vlog_is_signed(v);

   switch (vlog_kind(v)) {
   case V_EMPTY:
      op->subtype = vpiNullOp;
      break;
   case V_POSTFIX:
      op->subtype = vlog_subkind(v) == V_INCDEC_PLUS
         ? vpiPostIncOp : vpiPostDecOp;
      break;
   case V_PREFIX:
      op->subtype = vlog_subkind(v) == V_INCDEC_PLUS
         ? vpiPreIncOp : vpiPreDecOp;
      break;
   case V_CONCAT:
      op->subtype = vlog_has_value(v) ? vpiMultiConcatOp : vpiConcatOp;
      break;
   case V_BINARY:
      op->subtype = binary_op_type(vlog_subkind(v));
      break;
   case V_UNARY:
      op->subtype = unary_op_type(vlog_subkind(v));
      break;
   case V_COND_EXPR:
      op->subtype = vpiConditionOp;
      break;
   default:
      break;
   }

   return op;
}

static c_vpiObject *build_expr(vlog_node_t v)
{
   switch (vlog_kind(v)) {
   case V_STRING:
   case V_NUMBER:
   case V_REAL:
      return &(build_constant(v)->expr.object);
   case V_REF:
   case V_HIER_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         if (vlog_kind(d) == V_PORT_DECL && vlog_has_ref(d))
            d = vlog_ref(d);

         switch (vlog_kind(d)) {
         case V_NET_DECL:
            return build_net(d);
         case V_VAR_DECL:
         case V_LOCAL_DECL:
            return build_reg(d);
         default:
            break;
         }
      }
      return &(build_operation(v)->expr.object);
   case V_BINARY:
   case V_UNARY:
   case V_SYS_FCALL:
   case V_METHOD_CALL:
   case V_ARRAY_METHOD:
   case V_DYNAMIC_NEW:
   case V_EMPTY:
   case V_PREFIX:
   case V_POSTFIX:
   case V_OP_ASSIGN:
   case V_CONCAT:
   case V_STREAM:
   case V_COND_EXPR:
   case V_INSIDE:
   case V_PART_SELECT:
   case V_BIT_SELECT:   // XXX: check this
   case V_MEMBER_REF:
   case V_USER_FCALL:
   case V_CAST:
   case V_PATTERN_EXPR:
      return &(build_operation(v)->expr.object);
   default:
      fatal_trace("cannot build VPI expr for node kind %s",
                  vlog_kind_str(vlog_kind(v)));
   }

   return NULL;
}

static c_sysTaskCall *build_sysTaskCall(vlog_node_t where, c_callback *callback)
{
   c_sysTaskCall *call = new_object(sizeof(c_sysTaskCall), vpiSysTaskCall);
   init_sysTfCall(&call->systfcall, where, callback);

   return call;
}

static c_sysFuncCall *build_sysFuncCall(vlog_node_t where, c_callback *callback)
{
   c_sysFuncCall *call = new_object(sizeof(c_sysFuncCall), vpiSysFuncCall);
   init_sysTfCall(&call->systfcall, where, callback);

   return call;
}

static bool init_iterator(c_iterator *it, PLI_INT32 type, c_vpiObject *obj)
{
   if (obj == NULL)
      return false;   // Cannot iterate over the top level objects

   c_tfCall *call = is_tfCall(obj);
   if (call != NULL) {
      switch (type) {
      case vpiArgument:
         it->list = &(call->args);
         return true;
      default:
         return false;
      }
   }

   return false;
}

static rt_model_t *vpi_get_model(vpi_context_t *c)
{
   if (c->model != NULL)
      return c->model;

   return get_model();
}

static bool vpi_get_signal(vpi_context_t *c, c_vpiObject *obj,
                           rt_signal_t **s, uint32_t *offset)
{
   const jit_scalar_t *in = get_input(c, get_tfArg(obj));
   if (in == NULL || in[0].integer != VPI_ARG_SIGNAL)
      return false;

   sig_shared_t *ss = in[1].pointer;
   *s = container_of(ss, rt_signal_t, shared);
   *offset = in[2].integer;

   c_reg *reg = is_reg(obj);
   if (reg != NULL)
      *offset += reg->offset;

   return true;
}

static bool is_twostate(vlog_node_t decl)
{
   vlog_node_t type = vlog_get_type(decl);
   while (type != NULL && vlog_kind(type) == V_ENUM_DECL)
      type = vlog_get_type(vlog_type(type));

   if (type == NULL || vlog_kind(type) != V_DATA_TYPE)
      return false;

   switch (vlog_subkind(type)) {
   case DT_BIT:
   case DT_INT:
   case DT_SHORTINT:
   case DT_LONGINT:
   case DT_BYTE:
      return true;
   default:
      return false;
   }
}

static void vpi_unpack_number(int size, bool twostate, const uint64_t *abits,
                              const uint64_t *bbits, uint8_t *unpacked)
{
   for (int i = 0; i < size; i++) {
      const int pos = size - 1 - i;
      const uint8_t abit = (abits[pos / 64] >> (pos % 64)) & 1;
      const uint8_t bbit = (bbits[pos / 64] >> (pos % 64)) & 1;
      unpacked[i] = twostate ? abit & ~bbit : bbit << 1 | abit;
   }
}

static void vpi_pack_number(int size, const uint8_t *unpacked,
                            uint64_t *abits, uint64_t *bbits)
{
   const int nwords = (size + 63) / 64;
   for (int i = 0; i < nwords; i++)
      abits[i] = bbits[i] = 0;

   for (int i = 0; i < size; i++) {
      const int pos = size - 1 - i;
      abits[pos / 64] |= (uint64_t)(unpacked[i] & 1) << (pos % 64);
      bbits[pos / 64] |= (uint64_t)((unpacked[i] >> 1) & 1) << (pos % 64);
   }
}

static bool vpi_get_range(c_vpiObject *obj, int64_t *ileft, int64_t *iright)
{
   c_constant *left = NULL, *right = NULL;

   c_regArray *arr = is_regArray(obj);
   if (arr != NULL && arr->left != NULL) {
      left = is_constant(arr->left);
      right = is_constant(arr->right);
   }

   if (right == NULL || left == NULL) {
      vpi_error(vpiError, &(obj->loc), "object has unknown range");
      return false;
   }

   *ileft = number_integer(vlog_number(left->expr.where));
   *iright = number_integer(vlog_number(right->expr.where));

   return true;
}

static void vpi_lazy_elems(c_vpiObject *obj)
{
   c_regArray *arr = is_regArray(obj);
   assert(arr != NULL);

   int64_t left, right;
   if (!vpi_get_range(obj, &left, &right))
      return;

   PLI_UINT32 count = left > right ? left - right + 1 : right - left + 1;

   vpi_list_reserve(&arr->elems.list, count);

   PLI_UINT32 size = vlog_size(vlog_type(arr->decl.where));

   for (int64_t i = 0; i < count; i++) {
      c_reg *reg = new_object(sizeof(c_reg), vpiReg);
      init_abstractDecl(&(reg->decl), arr->decl.where);
      reg->decl.arg = arr->decl.arg;
      reg->size = size;
      reg->offset = left > right ? (count - 1 - i) * size : i * size;

      vpi_list_add(&arr->elems.list, &(reg->decl.object));
   }
}

////////////////////////////////////////////////////////////////////////////////
// Public API

DLLEXPORT
vpiHandle vpi_register_systf(p_vpi_systf_data systf_data_p)
{
   vpi_clear_error();

   VPI_TRACE("tfname=%s", systf_data_p->tfname);

   assert(systf_data_p->tfname[0] == '$');  // TODO: add test

   c_callback *cb = recycle_object(sizeof(c_callback), vpiCallback);
   cb->systf = *systf_data_p;
   cb->name  = ident_new(systf_data_p->tfname);

   vpiHandle handle = internal_handle_for(&cb->refcounted.object);
   APUSH(vpi_context()->systasks, handle);

   return handle;
}

DLLEXPORT
PLI_INT32 vpi_release_handle(vpiHandle object)
{
   vpi_clear_error();

   VPI_TRACE("handle=%s", handle_pp(object));

   vpi_context_t *c = vpi_context();
   handle_slot_t *slot = decode_handle(c, object);
   if (slot == NULL) {
      vpi_error(vpiError, NULL, "invalid handle %p", object);
      return 0;
   }
   else if (slot->kind == HANDLE_INTERNAL) {
      vpi_error(vpiError, &(slot->obj->loc), "cannot release this handle as "
                "it is owned by the system");
      return 0;
   }

   drop_handle(c, object);
   return 1;
}

DLLEXPORT
vpiHandle vpi_handle(PLI_INT32 type, vpiHandle refHandle)
{
   vpi_clear_error();

   VPI_TRACE("type=%s refHandle=%s", vpi_method_str(type),
             handle_pp(refHandle));

   vpi_context_t *c = vpi_context();

   if (refHandle == NULL) {
      switch (type) {
      case vpiSysTfCall:
         if (c->call != NULL)
            return user_handle_for(&c->call->tfcall.object);
         else
            return NULL;
      }
   }

   return NULL;
}

DLLEXPORT
vpiHandle vpi_handle_by_name(PLI_BYTE8 *name, vpiHandle scope)
{
   vpi_clear_error();

   VPI_TRACE("name=%s scope=%s", name, handle_pp(scope));

   vpi_error(vpiError, NULL, "sorry, objects cannot be found by name");
   return NULL;
}

DLLEXPORT
vpiHandle vpi_handle_by_index(vpiHandle handle, PLI_INT32 index)
{
   vpi_clear_error();

   VPI_TRACE("handle=%s index=%d", handle_pp(handle), index);

   c_vpiObject *obj = from_handle(handle);
   if (obj == NULL)
      return NULL;

   int64_t left, right;
   if (!vpi_get_range(obj, &left, &right))
      return NULL;

   const int64_t low = left < right ? left : right;
   const int64_t high = left < right ? right : left;

   if (index < low || index > high) {
      vpi_error(vpiError, &(obj->loc), "index %d out of range", index);
      return NULL;
   }

   c_regArray *arr = is_regArray(obj);
   if (arr != NULL) {
      vpiObjectList *elems = expand_lazy_list(&arr->decl.object, &arr->elems);
      assert(index - low < elems->count);
      return user_handle_for(elems->items[index - low]);
   }

   vpi_error(vpiError, &(obj->loc), "handle cannot be indexed");
   return NULL;
}

DLLEXPORT
vpiHandle vpi_iterate(PLI_INT32 type, vpiHandle refHandle)
{
   vpi_clear_error();

   VPI_TRACE("type=%s handle=%s", vpi_method_str(type), handle_pp(refHandle));

   c_vpiObject *obj = NULL;
   if (refHandle != NULL && (obj = from_handle(refHandle)) == NULL)
      return NULL;

   c_iterator *it = recycle_object(sizeof(c_iterator), vpiIterator);
   if (!init_iterator(it, type, obj)) {
      vpi_error(vpiError, obj ? &(obj->loc) : NULL,
                "relation %s not supported for handle %s",
                vpi_method_str(type), handle_pp(refHandle));
      return NULL;
   }

   return user_handle_for(&(it->refcounted.object));
}

DLLEXPORT
vpiHandle vpi_scan(vpiHandle iterator)
{
   vpi_clear_error();

   VPI_TRACE("iterator=%s", handle_pp(iterator));

   c_vpiObject *obj = from_handle(iterator);
   if (obj == NULL)
      return NULL;

   c_iterator *it = cast_iterator(obj);
   if (it == NULL)
      return NULL;

   if (it->pos < it->list->count)
      return user_handle_for(it->list->items[it->pos++]);

   drop_handle(vpi_context(), iterator);
   return NULL;
}

static bool is_sformatf(vlog_node_t v)
{
   return vlog_kind(v) == V_SYS_FCALL && icmp(vlog_ident(v), "$sformatf");
}

static bool vpi_get_string_id(vpi_context_t *c, c_vpiObject *obj,
                              vstring_t *id)
{
   // True if the type of the object is string: the value is the number of
   // an entry in the table of strings

   vlog_node_t where = NULL;
   c_operation *op = is_operation(obj);
   c_abstractDecl *decl = is_abstractDecl(obj);
   if (op != NULL && op->subtype != vpiNullOp)
      where = op->expr.where;
   else if (decl != NULL)
      where = decl->where;

   if (where == NULL || !vlog_is_string(where))
      return false;

   const jit_scalar_t *in = get_input(c, get_tfArg(obj));

   rt_signal_t *s;
   uint32_t offset;
   if (vpi_get_signal(c, obj, &s, &offset)) {
      uint64_t abits, bbits;
      vpi_pack_number(32, (const uint8_t *)signal_value(s) + offset, &abits,
                      &bbits);
      *id = abits & ~bbits;
   }
   else if (in != NULL && in[0].integer == 32)
      *id = in[1].integer;
   else
      *id = 0;

   return true;
}

static void vpi_format_vstring(vstring_t id, p_vpi_value value_p,
                               text_buf_t *tb)
{
   size_t len;
   const char *str = vstring_get(id, &len);

   if (value_p->format == vpiStringVal) {
      tb_catn(tb, str, len);
      value_p->value.str = (PLI_BYTE8 *)tb_get(tb);
      return;
   }

   // Convert to a vector
   const int width = MAX(1, len) * 8, nwords = (width + 63) / 64;
   uint64_t *mem LOCAL = xcalloc_array(nwords * 2, sizeof(uint64_t));
   for (size_t i = 0; i < len; i++)
      mem[i / 8] |= (uint64_t)(uint8_t)str[len - 1 - i] << ((i % 8) * 8);

   vpi_format_number(width, false, mem, mem + nwords, value_p, tb);
}

static bool vpi_parse_vstring(const s_vpi_value *value_p, vstring_t *id)
{
   if (value_p->format == vpiStringVal) {
      const char *str = (const char *)value_p->value.str;
      *id = vstring_new(str, strlen(str));
      return true;
   }

   // Convert from a vector without the zero characters
   int width = 32;
   if (value_p->format == vpiHexStrVal)
      width = MAX(8, strlen((const char *)value_p->value.str) * 4);

   const int nwords = (width + 63) / 64;
   uint64_t *mem LOCAL = xcalloc_array(nwords * 2, sizeof(uint64_t));
   if (!vpi_parse_number(value_p, width, mem, mem + nwords))
      return false;

   LOCAL_TEXT_BUF tb = tb_new();
   for (int i = (width + 7) / 8 - 1; i >= 0; i--) {
      const char ch = (mem[i / 8] >> ((i % 8) * 8)) & 0xff;
      if (ch != '\0')
         tb_append(tb, ch);
   }

   *id = vstring_new(tb_get(tb), tb_len(tb));
   return true;
}

DLLEXPORT
PLI_INT32 vpi_get(PLI_INT32 property, vpiHandle object)
{
   vpi_clear_error();

   VPI_TRACE("property=%s object=%s", vpi_property_str(property),
             handle_pp(object));

   if (object == NULL) {
      switch (property) {
      case vpiTimeUnit:
      case vpiTimePrecision:
         return time_exponent(simulation_precision(vpi_context()));
      default:
         return vpiUndefined;
      }
   }

   c_vpiObject *obj = from_handle(object);
   if (obj == NULL)
      return vpiUndefined;

   if (property == vpiType)
      return obj->type;

   if (property == vpiTimeUnit) {
      c_sysTfCall *call = is_sysTfCall(obj);
      if (call != NULL && vlog_kind(call->tfcall.where) == V_SYS_TCALL)
         return time_exponent(vlog_ival(call->tfcall.where));
      else if (call != NULL && is_sformatf(call->tfcall.where)) {
         vlog_node_t unit = vlog_param(call->tfcall.where, 0);
         return time_exponent(number_integer(vlog_number(unit)));
      }
   }

   vstring_t id;
   if (property == vpiSize && vpi_get_string_id(vpi_context(), obj, &id)) {
      size_t len;
      vstring_get(id, &len);
      return len * 8;
   }

   c_constant *con = is_constant(obj);
   if (con != NULL) {
      switch (property) {
      case vpiConstType:
         return con->subtype;
      case vpiSize:
         return con->size;
      case vpiSigned:
         return vlog_is_signed(con->expr.where);
      default:
         goto missing_property;
      }
   }

   c_operation *op = is_operation(obj);
   if (op != NULL) {
      switch (property) {
      case vpiSize:
         {
            if (op->subtype == vpiNullOp)
               return 0;

            const jit_scalar_t *in = get_input(vpi_context(), &(op->arg));
            if (in == NULL)
               goto missing_property;

            return in[0].integer < 0 ? 1 : in[0].integer;
         }
      case vpiOpType:
         return op->subtype;
      case vpiSigned:
         return op->is_signed;
      }
   }

   c_reg *reg = is_reg(obj);
   if (reg != NULL) {
      switch (property) {
      case vpiSize:
         return reg->size;
      case vpiSigned:
         return vlog_is_signed(reg->decl.where);
      }
   }

   c_net *net = is_net(obj);
   if (net != NULL) {
      switch (property) {
      case vpiSize:
         return net->size;
      case vpiSigned:
         return vlog_is_signed(net->decl.where);
      }
   }

missing_property:
   vpi_error(vpiError, &(obj->loc), "object does not have property %s",
             vpi_property_str(property));
   return vpiUndefined;
}

DLLEXPORT
void vpi_get_value(vpiHandle handle, p_vpi_value value_p)
{
   vpi_clear_error();

   VPI_TRACE("handle=%s value_p=%p", handle_pp(handle), value_p);

   c_vpiObject *obj = from_handle(handle);
   if (obj == NULL)
      return;

   vpi_context_t *c = vpi_context();
   tb_rewind(c->valuestr);

   c_constant *con = is_constant(obj);
   if (con != NULL) {
      switch (con->subtype) {
      case vpiStringConst:
         if (value_p->format == vpiStringVal) {
            number_t n = vlog_number(con->expr.where);
            for (int i = con->size/8 - 1; i >= 0; i--)
               tb_append(c->valuestr, number_byte(n, i));

            value_p->value.str = (PLI_BYTE8 *)tb_get(c->valuestr);
            return;
         }
         // Fall-through
      case vpiBinaryConst:
         {
            number_t n = vlog_number(con->expr.where);

            const uint64_t *abits, *bbits;
            number_get(n, &abits, &bbits);

            vpi_format_number(number_width(n), number_signed(n), abits, bbits,
                              value_p, c->valuestr);
            return;
         }

      case vpiRealConst:
         vpi_format_real(vlog_dval(con->expr.where), value_p, c->valuestr);
         return;
      }
   }

   c_tfArg *arg = get_tfArg(obj);
   const jit_scalar_t *in = get_input(c, arg);
   if (in == NULL)
      goto fail;

   vstring_t id;
   if (vpi_get_string_id(c, obj, &id)) {
      vpi_format_vstring(id, value_p, c->valuestr);
      return;
   }

   bool is_signed = false;
   c_operation *op = is_operation(obj);
   c_abstractDecl *decl = is_abstractDecl(obj);
   if (op != NULL)
      is_signed = op->is_signed;
   else if (decl != NULL)
      is_signed = vlog_is_signed(decl->where);

   rt_signal_t *s;
   uint32_t offset;
   if (vpi_get_signal(c, obj, &s, &offset)) {
      const size_t size = signal_size(s);
      const uint8_t *vals = signal_value(s) + offset * size;

      if (size == sizeof(double)) {
         vpi_format_real(unaligned_load(vals, double), value_p, c->valuestr);
         return;
      }
      else if (value_p->format == vpiStrengthVal) {
         vpi_format_strength(vals[(is_net(obj) ? is_net(obj)->size : 1) - 1],
                             value_p);
         return;
      }

      int width;
      c_reg *reg = is_reg(obj);
      c_net *net = is_net(obj);
      if (reg != NULL)
         width = reg->size;
      else if (net != NULL)
         width = net->size;
      else if (op != NULL)
         width = 1;   // Bit select of a net
      else
         goto fail;

      const int nwords = (width + 63) / 64;
      uint64_t *mem LOCAL = xmalloc_array(nwords * 2, sizeof(uint64_t));
      uint64_t *abits = mem, *bbits = mem + nwords;

      vpi_pack_number(width, vals, abits, bbits);

      vpi_format_number(width, is_signed, abits, bbits, value_p, c->valuestr);
   }
   else if (in[0].integer == VPI_ARG_REAL)
      vpi_format_real(in[1].real, value_p, c->valuestr);
   else if (in[0].integer == VPI_ARG_RANGE) {
      const uint64_t unknown = 1;
      if (value_p->format == vpiStrengthVal)
         vpi_format_strength(3, value_p);
      else
         vpi_format_number(1, false, &unknown, &unknown, value_p,
                           c->valuestr);
   }
   else if (in[0].integer < 0)
      goto fail;
   else if (in[0].integer <= 64) {
      uint64_t abits[1] = { in[1].integer };
      uint64_t bbits[1] = { in[2].integer };

      vpi_format_number(in[0].integer, is_signed, abits, bbits, value_p,
                        c->valuestr);
   }
   else
      vpi_format_number(in[0].integer, is_signed, in[1].pointer,
                        in[2].pointer, value_p, c->valuestr);

   return;

 fail:
   vpi_error(vpiError, &(obj->loc), "cannot evaluate %s", handle_pp(handle));
}

DLLEXPORT
vpiHandle vpi_put_value(vpiHandle handle, p_vpi_value value_p,
                        p_vpi_time time_p, PLI_INT32 flags)
{
   vpi_clear_error();

   VPI_TRACE("handle=%s value_p=%p", handle_pp(handle), value_p);

   c_vpiObject *obj = from_handle(handle);
   if (obj == NULL)
      return NULL;

   vpi_context_t *c = vpi_context();

   c_sysFuncCall *fcall = is_sysFuncCall(obj);
   if (fcall != NULL && c->args != NULL) {
      c->returned = true;

      if (is_sformatf(fcall->systfcall.tfcall.where)) {
         vstring_t id = 0;
         vpi_parse_vstring(value_p, &id);
         c->args[0].integer = id;
         c->args[1].integer = 0;
         return NULL;
      }

      switch (fcall->systfcall.callback->systf.sysfunctype) {
      case vpiTimeFunc:
         {
            assert(value_p->format == vpiTimeVal);

            const p_vpi_time tm = value_p->value.time;
            c->args[0].integer = (uint64_t)tm->high << 32 | tm->low;
            c->args[1].integer = 0;

            return NULL;
         }

      case vpiIntFunc:
         {
            switch (value_p->format) {
            case vpiIntVal:
               // TODO: mask should be based on result size
               c->args[0].integer = value_p->value.integer & 0xffffffff;
               c->args[1].integer = 0;
               break;
            case vpiVectorVal:
               c->args[0].integer = value_p->value.vector[0].aval;
               c->args[1].integer = value_p->value.vector[0].bval;
               break;
            default:
               vpi_error(vpiError, &(obj->loc), "unsupported format %d",
                         value_p->format);
            }

            return NULL;
         }

      case vpiSizedFunc:
      case vpiSizedSignedFunc:
         {
            const unsigned size =
               vpi_func_size(fcall->systfcall.callback->name);
            const int nwords = (size + 63) / 64;

            if (nwords == 1) {
               uint64_t abits, bbits;
               vpi_parse_number(value_p, size, &abits, &bbits);
               c->args[0].integer = abits;
               c->args[1].integer = bbits;
            }
            else {
               uint64_t *bits =
                  tlab_alloc(c->tlab, nwords * 2 * sizeof(uint64_t));
               vpi_parse_number(value_p, size, bits, bits + nwords);
               c->args[0].pointer = bits;
               c->args[1].pointer = bits + nwords;
            }

            return NULL;
         }

      case vpiRealFunc:
         {
            assert(value_p->format == vpiRealVal);

            c->args[0].real = value_p->value.real;
            return NULL;
         }
      }
   }

   rt_signal_t *s;
   uint32_t offset;
   c_reg *reg = is_reg(obj);
   c_tfArg *arg = get_tfArg(obj);
   const jit_scalar_t *in = get_input(c, arg);
   vstring_t id;
   const bool is_string = vpi_get_string_id(c, obj, &id);
   if (is_string && !vpi_parse_vstring(value_p, &id))
      return NULL;

   if (reg != NULL && vpi_get_signal(c, obj, &s, &offset)) {
      if (get_active_proc() == NULL) {
         vpi_error(vpiError, &(obj->loc), "cannot change value of %s outside "
                   "of a process", handle_pp(handle));
         return NULL;
      }

      if (is_string) {
         const uint64_t abits = id, bbits = 0;
         uint8_t unpacked[32];
         vpi_unpack_number(32, true, &abits, &bbits, unpacked);
         deposit_signal(vpi_get_model(c), s, unpacked, offset, 32);
         return NULL;
      }

      if (signal_size(s) == sizeof(double)) {
         double real;
         if (vpi_parse_real(value_p, &real))
            deposit_signal(vpi_get_model(c), s, &real, offset, 1);
         return NULL;
      }

      const int nwords = (reg->size + 63) / 64;
      uint64_t *bits LOCAL = xmalloc_array(nwords * 2, sizeof(uint64_t));
      if (!vpi_parse_number(value_p, reg->size, bits, bits + nwords))
         return NULL;

      uint8_t *unpacked LOCAL = xmalloc_array(reg->size, sizeof(uint8_t));
      vpi_unpack_number(reg->size, is_twostate(reg->decl.where), bits,
                        bits + nwords, unpacked);

      deposit_signal(vpi_get_model(c), s, unpacked, offset, reg->size);
      return NULL;
   }
   else if (in != NULL && in[0].integer == VPI_ARG_REAL) {
      // The value is fetched by vpi_fetch_output after the call
      if (vpi_parse_real(value_p, &(arg->real)))
         arg->written = true;
      return NULL;
   }
   else if (in != NULL && in[0].integer >= 0) {
      const int nwords = (in[0].integer + 63) / 64;
      if (arg->nwords < nwords) {
         arg->output = pool_malloc_array(c->pool, nwords * 2,
                                         sizeof(uint64_t));
         arg->nwords = nwords;
      }

      if (is_string) {
         arg->output[0] = id;
         arg->output[nwords] = 0;
         arg->written = true;
      }
      else if (vpi_parse_number(value_p, in[0].integer, arg->output,
                                arg->output + nwords))
         arg->written = true;
      return NULL;
   }

   vpi_error(vpiError, &(obj->loc), "cannot change value of %s",
             handle_pp(handle));
   return NULL;
}

vpi_context_t *vpi_context_new(void)
{
   assert(global_context == NULL);

   vpi_context_t *c = global_context = xcalloc(sizeof(vpi_context_t));
   c->objcache = hash_new(128);
   c->outputs  = hash_new(128);
   c->valuestr = tb_new();
   c->pool     = pool_new();

   vpi_register_builtins();

   return c;
}

void vpi_context_initialise(vpi_context_t *c, tree_t top, rt_model_t *model,
                            jit_t *jit, int argc, char **argv)
{
   assert(c->model == NULL);
   assert(c->top == NULL);
   assert(c->jit == NULL);

   c->model = model;
   c->top   = top;
   c->jit   = jit;
}

void vpi_set_plusargs(vpi_context_t *c, int argc, char **argv)
{
   // These are not copied so must exist until the context is freed
   c->nplusargs = argc;
   c->plusargs  = argv;
}

const char *vpi_find_plusarg(const char *prefix, size_t len)
{
   // Returns the rest of the first argument which starts with the prefix

   vpi_context_t *c = vpi_context();

   for (int i = 0; i < c->nplusargs; i++) {
      assert(c->plusargs[i][0] == '+');
      if (strncmp(c->plusargs[i] + 1, prefix, len) == 0)
         return c->plusargs[i] + 1 + len;
   }

   return NULL;
}

static void vpi_handles_diag(vpi_context_t *c, diag_t *d, handle_kind_t kind)
{
   for (int i = 0; i < c->num_handles; i++) {
      handle_slot_t *slot = &(c->handles[i]);
      if (slot->obj == NULL || slot->kind != kind)
         continue;

      diag_printf(d, "\n%s", handle_pp(encode_handle(slot, i)));

      c_refcounted *rc = is_refcounted(slot->obj);
      if (rc != NULL)
         diag_printf(d, " with %d reference%s", rc->refcount,
                     rc->refcount != 1 ? "s" : "");
   }
}

static void vpi_check_leaks(vpi_context_t *c)
{
   int nuser = 0, ninternal UNUSED = 0;
   for (int i = 0; i < c->num_handles; i++) {
      if (c->handles[i].obj == NULL)
         continue;
      else if (c->handles[i].kind == HANDLE_INTERNAL)
         ninternal++;
      else
         nuser++;
   }

   if (nuser > 0) {
      diag_t *d = diag_new(DIAG_WARN, NULL);
      diag_printf(d, "VPI program exited with %d active handles", nuser);
      vpi_handles_diag(c, d, HANDLE_USER);
      diag_emit(d);
   }

#ifdef DEBUG
   if (ninternal > 0) {
      diag_t *d = diag_new(DIAG_DEBUG, NULL);
      diag_printf(d, "VPI program exited with %d active internal handles",
                  ninternal);
      vpi_handles_diag(c, d, HANDLE_INTERNAL);
      diag_emit(d);
   }
#endif
}

static void free_deferred(deferred_call_t *d)
{
   if (d->inputs != NULL) {
      const unsigned nslots = d->call->tfcall.nslots;
      for (int i = 1 + VPI_ARG_FIRST; i < nslots; i += 3) {
         if (d->inputs[i].integer > 64)
            free(d->inputs[i + 1].pointer);
      }

      free(d->inputs);
   }

   if (d->last != NULL)
      tb_free(d->last);

   free(d);
}

static void free_deferred_list(deferred_call_t **list)
{
   for (deferred_call_t *it = *list, *next; it; it = next) {
      next = it->next;
      free_deferred(it);
   }

   *list = NULL;
}

void vpi_context_free(vpi_context_t *c)
{
   if (opt_get_int(OPT_PLI_DEBUG)) {
      // Release all system call handles to prevent false positives
      for (int i = 0; i < c->syscalls.count; i++) {
         c_sysTfCall *call = is_sysTfCall(c->syscalls.items[i]);
         assert(call != NULL);

         if (call->handle != NULL)
            drop_handle(c, call->handle);
      }

      for (int i = 0; i < c->systasks.count; i++)
         drop_handle(c, c->systasks.items[i]);

      vpi_check_leaks(c);
   }

   vpi_reset_builtins();

   assert(c == global_context);
   global_context = NULL;

   free_deferred_list(&(c->strobes));
   free_deferred_list(&(c->monitors));

   if (c->strtab != NULL)
      shash_free(c->strtab);

   ACLEAR(c->syscalls);
   ACLEAR(c->systasks);
   ACLEAR(c->recycle);

#ifdef DEBUG
   size_t alloc, npages;
   pool_stats(c->pool, &alloc, &npages);
   if (npages > 1)
      debugf("VPI allocated %zu bytes in %zu pages", alloc, npages);
#endif

   pool_free(c->pool);
   tb_free(c->valuestr);
   hash_free(c->objcache);
   hash_free(c->outputs);
   free(c->spill);
   free(c->handles);
   free(c);
}

////////////////////////////////////////////////////////////////////////////////
// Foreign function interface

vpiHandle vpi_bind_foreign(ident_t name, vlog_node_t where)
{
   vpi_context_t *c = vpi_context();

   c_vpiObject *obj = hash_get(c->objcache, where);
   if (obj != NULL) {
      c_sysTfCall *call = is_sysTfCall(obj);
      assert(call != NULL);
      return call->handle;
   }

   for (int i = 0; i < c->systasks.count; i++) {
      c_vpiObject *obj = from_handle(c->systasks.items[i]);
      if (obj == NULL)
         continue;

      c_callback *cb = is_callback(obj);
      assert(cb != NULL);

      if (cb->name != name)
         continue;

      c_sysTfCall *call;
      if (cb->systf.type == vpiSysTask)
         call = &(build_sysTaskCall(where, cb)->systfcall);
      else
         call = &(build_sysFuncCall(where, cb)->systfcall);

      call->handle = internal_handle_for(&(call->tfcall.object));

      hash_put(c->objcache, where, call);
      return call->handle;
   }

   return NULL;
}

static const jit_scalar_t *vpi_collect_args(vpi_context_t *c,
                                            const jit_scalar_t *args,
                                            unsigned nslots)
{
   // This must match irgen_send_args which passes the last arguments in
   // memory if there are too many

   if (nslots < JIT_MAX_ARGS - 1)
      return args;

   if (nslots > c->spill_size) {
      c->spill = xrealloc_array(c->spill, nslots, sizeof(jit_scalar_t));
      c->spill_size = nslots;
   }

   const int fixed = 1 + VPI_ARG_FIRST;
   for (int i = 0; i < fixed; i++)
      c->spill[i] = args[i];

   const jit_scalar_t *src = args;
   int pos = fixed;
   for (int i = fixed; i < nslots; i += 3) {
      // The size is followed by either one value with two slots or a
      // real number and one padding value
      int part = 1;
      for (int done = 0; done < 3; done += part) {
         if (done == 1 && c->spill[i].integer != VPI_ARG_REAL
             && c->spill[i].integer != VPI_ARG_NONE)
            part = 2;

         if (src == args && pos + part >= JIT_MAX_ARGS - 1) {
            src = args[JIT_MAX_ARGS - 1].pointer;
            pos = 0;
         }

         for (int j = 0; j < part; j++)
            c->spill[i + done + j] = src[pos++];
      }
   }

   return c->spill;
}

static bool is_time_function(vlog_node_t v)
{
   // The parser scales the result of these to the units of the module

   switch (vlog_kind(v)) {
   case V_BINARY:
      return is_time_function(vlog_left(v));
   case V_SYS_FCALL:
      {
         ident_t name = vlog_ident(v);
         return icmp(name, "$time") || icmp(name, "$stime")
            || icmp(name, "$realtime");
      }
   default:
      return false;
   }
}

static void snapshot_inputs(vpi_context_t *c, c_tfCall *call, text_buf_t *tb)
{
   // Copy the values of all the arguments of a monitor except those which
   // only depend on time, see 1800-2023 section 21.2.3

   for (int i = 0; i < call->args.count; i++) {
      c_vpiObject *obj = call->args.items[i];
      const jit_scalar_t *in = get_input(c, get_tfArg(obj));
      if (in == NULL || is_time_function(vlog_param(call->where, i)))
         continue;

      rt_signal_t *s;
      uint32_t offset;
      if (vpi_get_signal(c, obj, &s, &offset)) {
         size_t width = 1;
         c_reg *reg = is_reg(obj);
         c_net *net = is_net(obj);
         if (signal_size(s) == 1 && reg != NULL)
            width = reg->size;
         else if (signal_size(s) == 1 && net != NULL)
            width = net->size;

         const char *value = signal_value(s);
         tb_catn(tb, value + offset * signal_size(s),
                 width * signal_size(s));
      }
      else if (in[0].integer > 64) {
         const size_t nbytes = (in[0].integer + 63) / 64 * sizeof(uint64_t);
         tb_catn(tb, in[1].pointer, nbytes);
         tb_catn(tb, in[2].pointer, nbytes);
      }
      else
         tb_catn(tb, (const char *)(in + 1), 2 * sizeof(jit_scalar_t));
   }
}

static bool monitor_changed(vpi_context_t *c, deferred_call_t *d)
{
   text_buf_t *tb = tb_new();
   snapshot_inputs(c, &(d->call->tfcall), tb);

   if (d->last != NULL && tb_len(d->last) == tb_len(tb)
       && memcmp(tb_get(d->last), tb_get(tb), tb_len(tb)) == 0) {
      tb_free(tb);
      return false;
   }

   if (d->last != NULL)
      tb_free(d->last);

   d->last = tb;
   return true;
}

static void run_deferred(vpi_context_t *c, deferred_call_t *d)
{
   assert(c->deferred == NULL);
   c->deferred = d;
   model_call_closure(vpi_get_model(c), d->scope, &(d->closure));
   c->deferred = NULL;
}

static void schedule_end_of_step(vpi_context_t *c);

static void end_of_step_cb(rt_model_t *m, void *user)
{
   vpi_context_t *c = user;
   c->monitor_event = false;

   if (c->call != NULL)
      c->stopped = true;

   if (c->stopped)
      return;    // Stopped by $finish or an error in a system task

   deferred_call_t *strobes = c->strobes;
   c->strobes = NULL;

   for (deferred_call_t *it = strobes; it && c->call == NULL; it = it->next)
      run_deferred(c, it);

   free_deferred_list(&strobes);

   for (deferred_call_t *it = c->monitors; it && c->call == NULL;
        it = it->next) {
      if (it->kind != VPI_DEFER_MONITOR || !c->monitor_off)
         run_deferred(c, it);
   }

   c->monitor_now = false;

   if (c->monitors != NULL)
      schedule_end_of_step(c);
}

static void schedule_end_of_step(vpi_context_t *c)
{
   if (!c->monitor_event) {
      model_set_phase_cb(vpi_get_model(c), END_TIME_STEP, end_of_step_cb, c);
      c->monitor_event = true;
   }
}

static void defer_call(vpi_context_t *c, c_sysTfCall *call, vpi_defer_t kind)
{
   const ffi_closure_t *closure = c->inputs[2 + VPI_ARG_FIRST].pointer;
   const size_t extra = (closure->nargs - 1) * sizeof(jit_scalar_t);

   deferred_call_t *d = xcalloc(sizeof(deferred_call_t) + extra);
   d->call  = call;
   d->kind  = kind;
   d->scope = vpi_calling_scope();
   ffi_copy_closure(&(d->closure), closure);

   const unsigned nslots = call->tfcall.nslots;
   d->inputs = xmalloc_array(nslots, sizeof(jit_scalar_t));
   memcpy(d->inputs, c->inputs, nslots * sizeof(jit_scalar_t));

   for (int i = 1 + VPI_ARG_FIRST; i < nslots; i += 3) {
      const int64_t size = d->inputs[i].integer;
      if (size > 64) {
         // This memory belongs to the caller
         const size_t nwords = (size + 63) / 64;
         uint64_t *copy = xmalloc_array(nwords * 2, sizeof(uint64_t));
         memcpy(copy, d->inputs[i + 1].pointer, nwords * sizeof(uint64_t));
         memcpy(copy + nwords, d->inputs[i + 2].pointer,
                nwords * sizeof(uint64_t));
         d->inputs[i + 1].pointer = copy;
         d->inputs[i + 2].pointer = copy + nwords;
      }
   }

   deferred_call_t **p;
   if (kind == VPI_DEFER_STROBE)
      p = &(c->strobes);
   else {
      p = &(c->monitors);

      for (deferred_call_t **it = p; kind == VPI_DEFER_MONITOR && *it; ) {
         deferred_call_t *old = *it;
         if (old->kind == VPI_DEFER_MONITOR) {
            *it = old->next;
            free_deferred(old);
         }
         else
            it = &(old->next);
      }
   }

   for (; *p; p = &((*p)->next));
   *p = d;

   schedule_end_of_step(c);
}

static bool resume_deferred(vpi_context_t *c, c_sysTfCall *call)
{
   // Merge the arguments evaluated by the first call, returns false if
   // there is nothing to print

   deferred_call_t *d = c->deferred;
   assert(d != NULL && d->call == call);

   const unsigned nslots = call->tfcall.nslots;
   if (c->inputs != c->spill) {
      if (nslots > c->spill_size) {
         c->spill = xrealloc_array(c->spill, nslots, sizeof(jit_scalar_t));
         c->spill_size = nslots;
      }

      memcpy(c->spill, c->inputs, nslots * sizeof(jit_scalar_t));
      c->inputs = c->spill;
   }

   for (int i = 1 + VPI_ARG_FIRST; i < nslots; i += 3) {
      if (c->spill[i].integer == VPI_ARG_NONE)
         memcpy(c->spill + i, d->inputs + i, 3 * sizeof(jit_scalar_t));
   }

   if (d->kind == VPI_DEFER_STROBE)
      return true;

   const bool changed = monitor_changed(c, d);
   return changed || (d->kind == VPI_DEFER_MONITOR && c->monitor_now);
}

void vpi_enable_monitor(bool enable)
{
   vpi_context_t *c = vpi_context();
   c->monitor_off = !enable;
   c->monitor_now = enable;

   if (enable && c->monitors != NULL)
      schedule_end_of_step(c);
}

void vpi_close_monitors(PLI_INT32 fd)
{
   // Remove any $fmonitor which writes to a file that is being closed

   vpi_context_t *c = vpi_context();

   for (deferred_call_t **p = &(c->monitors); *p; ) {
      deferred_call_t *d = *p;
      const unsigned slot = 4 + VPI_ARG_FIRST;
      if (d->kind == VPI_DEFER_FILE_MONITOR
          && slot < d->call->tfcall.nslots
          && (PLI_INT32)d->inputs[slot + 1].integer == fd) {
         *p = d->next;
         free_deferred(d);
      }
      else
         p = &(d->next);
   }
}

void vpi_call_foreign(vpiHandle handle, jit_scalar_t *args, tlab_t *tlab)
{
   c_vpiObject *obj = from_handle(handle);
   if (obj == NULL)
      jit_msg(NULL, DIAG_FATAL, "called invalid system task");

   c_sysTfCall *call = is_sysTfCall(obj);
   assert(call != NULL);

   vpi_context_t *c = vpi_context();

   // Other processes can still run in the same time step after a call
   // which did not return because it stopped the simulation
   if (c->call != NULL)
      c->stopped = true;

   c->call = call;
   c->args = args;
   c->inputs = vpi_collect_args(c, args, call->tfcall.nslots);
   c->tlab = tlab;
   c->returned = false;

   bool skip = false;
   const vpi_defer_t defer = vpi_get_defer(call->callback->name);
   if (defer != VPI_DEFER_NONE) {
      if (c->inputs[1 + VPI_ARG_FIRST].integer == VPI_ARG_DEFER) {
         defer_call(c, call, defer);
         skip = true;
      }
      else if (c->deferred != NULL)
         skip = !resume_deferred(c, call);
   }

   if (!skip)
      (*call->callback->systf.calltf)(call->callback->systf.user_data);

   assert(c->call == call);
   c->call = NULL;
   c->args = NULL;
   c->inputs = NULL;
   c->tlab = NULL;

   if (call->callback->systf.type == vpiSysFunc && !c->returned)
      jit_msg(NULL, DIAG_FATAL, "system function %s did not return a value",
              call->callback->systf.tfname);
}

bool vpi_open_memory(vpiHandle handle, vpi_memory_t *mem)
{
   vpi_context_t *c = vpi_context();
   c_vpiObject *obj = from_handle(handle);
   if (obj == NULL)
      return false;

   c_regArray *arr = is_regArray(obj);
   if (arr == NULL || !vpi_get_signal(c, obj, &mem->signal, &mem->offset)
       || signal_size(mem->signal) != 1)
      return false;

   mem->decl = arr->decl.where;

   if (vlog_is_real(mem->decl))
      return false;

   int64_t left, right;
   vlog_node_t dim = vlog_range(mem->decl, 0);
   vlog_bounds(dim, &left, &right);
   mem->low = MIN(left, right);
   mem->high = MAX(left, right);

   const unsigned nwords = vlog_size(mem->decl);
   mem->per_addr = nwords / vlog_size(dim);
   mem->width = vlog_size(vlog_type(mem->decl));

   // Reading or writing the whole signal at once avoids splitting it
   // into one nexus for every word
   const size_t nbytes = (size_t)nwords * mem->width;
   const uint8_t *value = signal_value(mem->signal);
   mem->bits = xmalloc(nbytes);
   memcpy(mem->bits, value + mem->offset, nbytes);

   return true;
}

void vpi_close_memory(vpi_memory_t *mem, bool write)
{
   if (write) {
      const size_t nbytes = (size_t)vlog_size(mem->decl) * mem->width;
      deposit_signal(vpi_get_model(vpi_context()), mem->signal, mem->bits,
                     mem->offset, nbytes);
   }

   free(mem->bits);
   mem->bits = NULL;
}

static uint8_t *vpi_find_word(vpi_memory_t *mem, int64_t addr, unsigned nth)
{
   // Words are stored in index order starting from the left bounds

   assert(addr >= mem->low && addr <= mem->high);
   assert(nth < mem->per_addr);

   size_t pos = 0;
   unsigned stride = vlog_size(mem->decl), rem = nth;
   const int ndims = vlog_ranges(mem->decl);
   for (int i = 0; i < ndims; i++) {
      vlog_node_t dim = vlog_range(mem->decl, i);
      const unsigned length = vlog_size(dim);
      stride /= length;

      int64_t index;
      if (i == 0)
         index = addr - mem->low;
      else {
         index = rem / stride;
         rem %= stride;
      }

      int64_t left, right;
      vlog_bounds(dim, &left, &right);

      pos += (left > right ? length - 1 - index : index) * stride;
   }

   return mem->bits + pos * mem->width;
}

void vpi_put_word(vpi_memory_t *mem, int64_t addr, unsigned nth,
                  const uint64_t *abits, const uint64_t *bbits)
{
   vpi_unpack_number(mem->width, is_twostate(mem->decl), abits, bbits,
                     vpi_find_word(mem, addr, nth));
}

void vpi_get_word(vpi_memory_t *mem, int64_t addr, unsigned nth,
                  uint64_t *abits, uint64_t *bbits)
{
   vpi_pack_number(mem->width, vpi_find_word(mem, addr, nth), abits, bbits);
}

typedef struct {
   vlog_node_t node;
   unsigned    count;
   unsigned    pos;
} find_node_t;

typedef struct {
   vlog_node_t scope;
   unsigned    count;
} name_scope_t;

typedef A(name_scope_t) name_scopes_t;

static void find_node_cb(vlog_node_t v, void *ctx)
{
   find_node_t *f = ctx;
   f->count++;
   if (v == f->node)
      f->pos = f->count;
}

static void collect_scopes_cb(vlog_node_t v, void *ctx)
{
   switch (vlog_kind(v)) {
   case V_SEQ_BLOCK:
   case V_FORK:
      if (!vlog_has_ident(v))
         return;
      // Fall-through
   case V_TASK_DECL:
   case V_FUNC_DECL:
      {
         name_scopes_t *list = ctx;
         APUSH(*list, ((name_scope_t){ .scope = v }));
      }
      break;
   default:
      break;
   }
}

static const char *call_block_path(vpi_context_t *c, c_tfCall *call,
                                   vlog_node_t body)
{
   // Names of the tasks, functions and named blocks around a call

   if (call->blocks != NULL)
      return call->blocks;

   SCOPED_A(name_scope_t) scopes = AINIT;
   vlog_visit(body, collect_scopes_cb, &scopes);

   LOCAL_TEXT_BUF tb = tb_new();

   for (int i = 0; i < scopes.count; i++) {
      find_node_t f = { .node = call->where };
      vlog_visit(scopes.items[i].scope, find_node_cb, &f);
      scopes.items[i].count = f.pos > 0 ? f.count : 0;
   }

   for (;;) {
      // A scope has more nodes than those inside it
      name_scope_t *outer = NULL;
      for (int i = 0; i < scopes.count; i++) {
         name_scope_t *ns = &(scopes.items[i]);
         if (ns->count > 0 && (outer == NULL || ns->count > outer->count))
            outer = ns;
      }

      if (outer == NULL)
         break;

      tb_append(tb, '.');
      tb_istr(tb, vlog_ident(outer->scope));
      outer->count = 0;
   }

   char *copy = pool_malloc(c->pool, tb_len(tb) + 1);
   memcpy(copy, tb_get(tb), tb_len(tb) + 1);

   return (call->blocks = copy);
}

static rt_scope_t *scope_for_context(rt_scope_t *s, void *context)
{
   if (s->kind == SCOPE_INSTANCE && *mptr_get(s->privdata) == context)
      return s;

   for (int i = 0; i < s->children.count; i++) {
      rt_scope_t *r = scope_for_context(s->children.items[i], context);
      if (r != NULL)
         return r;
   }

   return NULL;
}

rt_scope_t *vpi_context_scope(rt_model_t *m, void *context)
{
   rt_scope_t *active = get_active_scope(m);
   if (active != NULL && *mptr_get(active->privdata) == context)
      return active;

   return scope_for_context(root_scope(m), context) ?: active;
}

rt_scope_t *vpi_calling_scope(void)
{
   // A task may be called from another instance than its own

   vpi_context_t *c = vpi_context();
   if (c->inputs == NULL)
      return NULL;

   rt_model_t *m = c->model ?: get_model_or_null();
   if (m == NULL)
      return NULL;   // There is no hierarchy in a constant function

   return vpi_context_scope(m, c->inputs[1].pointer);
}

static void scope_name(rt_scope_t *s, text_buf_t *tb)
{
   if (s->kind == SCOPE_ROOT)
      return;

   scope_name(s->parent, tb);

   if (s->parent->kind != SCOPE_ROOT) {
      tree_t hier = tree_decl(s->parent->where, 0);
      if (tree_subkind(hier) == T_COMPONENT)
         return;   // Skip implicit block for components

      tb_append(tb, '.');
   }

   tb_istr(tb, tree_ident(s->where));
}

vlog_node_t vpi_scope_body(rt_scope_t *s)
{
   if (s->kind != SCOPE_INSTANCE || tree_decls(s->where) == 0)
      return NULL;

   tree_t hier = tree_decl(s->where, 0);
   if (tree_kind(hier) != T_HIER)
      return NULL;

   tree_t wrap = tree_ref(hier);
   return tree_kind(wrap) == T_VERILOG ? tree_vlog(wrap) : NULL;
}

static void find_time_unit_cb(vlog_node_t v, void *context)
{
   int64_t *unit = context;
   if (vlog_kind(v) == V_SYS_TCALL)
      *unit = vlog_ival(v);
}

void vpi_scope_timescale(rt_scope_t *s, int64_t *unit, int64_t *precision)
{
   // Only the calls of system tasks store the time unit so it is zero for
   // a module without any

   vpi_context_t *c = vpi_context();
   *unit = *precision = 0;

   if (c->call != NULL && s == vpi_calling_scope())
      *unit = vlog_ival(c->call->tfcall.where);

   for (; s != NULL; s = s->parent) {
      vlog_node_t body = vpi_scope_body(s);
      if (body == NULL)
         break;

      if (*unit == 0)
         vlog_visit(body, find_time_unit_cb, unit);

      ident_t name = vlog_ident(body);
      if (ident_rfrom(name, '%') == name
          || (vlog_flags(body) & VLOG_F_NESTED)) {
         *precision = vlog_ival(body);
         break;
      }

      // A generate block has the time scale of the module around it
   }
}

void vpi_format_scope(rt_scope_t *s, text_buf_t *tb)
{
   scope_name(s, tb);

   vpi_context_t *c = vpi_context();
   vlog_node_t body = vpi_scope_body(s);
   if (body != NULL && c->call != NULL && s == vpi_calling_scope())
      tb_cat(tb, call_block_path(c, &(c->call->tfcall), body));
}

bool vpi_is_string(vpiHandle handle)
{
   // True for a string literal or a concatenation of string literals

   c_vpiObject *obj = from_handle(handle);
   if (obj == NULL)
      return false;

   c_constant *con = is_constant(obj);
   if (con != NULL)
      return con->subtype == vpiStringConst;

   c_operation *op = is_operation(obj);
   if (op == NULL)
      return false;
   else if (vlog_kind(op->expr.where) == V_REF) {
      // A parameter without a type has the type of its value
      vlog_node_t d = vlog_ref(op->expr.where);
      switch (vlog_kind(d)) {
      case V_PARAM_DECL:
      case V_LOCALPARAM:
         {
            vlog_node_t type = vlog_type(d);
            return vlog_kind(type) == V_DATA_TYPE
               && (vlog_flags(type) & VLOG_F_FOLDED)
               && vlog_has_value(d) && vlog_kind(vlog_value(d)) == V_STRING;
         }
      default:
         return false;
      }
   }
   else if (op->subtype != vpiConcatOp)
      return false;

   const int nparams = vlog_params(op->expr.where);
   for (int i = 0; i < nparams; i++) {
      if (vlog_kind(vlog_param(op->expr.where, i)) != V_STRING)
         return false;
   }

   return true;
}

bool vpi_is_formatted(vpiHandle handle)
{
   // True if the type of the argument is string

   vstring_t id;
   c_vpiObject *obj = from_handle(handle);
   return obj != NULL && vpi_get_string_id(vpi_context(), obj, &id);
}

bool vpi_is_pattern(vpiHandle handle)
{
   // True if the value is already formatted for the %p specifier

   c_vpiObject *obj = from_handle(handle);
   c_operation *op = obj != NULL ? is_operation(obj) : NULL;
   if (op == NULL || op->subtype == vpiNullOp)
      return false;

   vlog_node_t where = op->expr.where;
   return vlog_kind(where) == V_CAST && vlog_subkind(where) == V_CAST_PATTERN;
}

bool vpi_is_real(vpiHandle handle)
{
   c_vpiObject *obj = from_handle(handle);
   if (obj == NULL)
      return false;

   c_constant *con = is_constant(obj);
   if (con != NULL)
      return con->subtype == vpiRealConst;

   vpi_context_t *c = vpi_context();

   rt_signal_t *s;
   uint32_t offset;
   if (vpi_get_signal(c, obj, &s, &offset))
      return signal_size(s) == sizeof(double);

   const jit_scalar_t *in = get_input(c, get_tfArg(obj));
   return in != NULL && in[0].integer == VPI_ARG_REAL;
}

void vpi_fetch_output(vlog_node_t where, jit_scalar_t *args, tlab_t *tlab)
{
   // Return the value written to an argument by the last system task call
   // or the old value which was passed in if there was none

   c_tfArg *arg = hash_get(vpi_context()->outputs, where);
   const int64_t size = args[1].integer;

   if (arg == NULL || !arg->written) {
      args[0] = args[2];
      args[1] = args[3];
      return;
   }

   arg->written = false;

   const int nwords = (size + 63) / 64;
   if (size == VPI_ARG_REAL)
      args[0].real = arg->real;
   else if (size <= 64) {
      args[0].integer = arg->output[0];
      args[1].integer = arg->output[nwords];
   }
   else {
      // The variable refers to this copy after the next call
      const size_t nbytes = nwords * 2 * sizeof(uint64_t);
      uint64_t *bits = tlab_alloc(tlab, nbytes);
      memcpy(bits, arg->output, nbytes);

      args[0].pointer = bits;
      args[1].pointer = bits + nwords;
   }
}

static c_callback *find_systf(ident_t name)
{
   vpi_context_t *c = vpi_context();

   for (int i = 0; i < c->systasks.count; i++) {
      c_vpiObject *obj = from_handle(c->systasks.items[i]);
      if (obj == NULL)
         continue;

      c_callback *cb = is_callback(obj);
      assert(cb != NULL);

      if (cb->name == name)
         return cb;
   }

   return NULL;
}

bool vpi_is_systf(ident_t name)
{
   // Not known when the VPI library was not initialised
   return global_context == NULL || find_systf(name) != NULL;
}

PLI_INT32 vpi_func_type(ident_t name)
{
   c_callback *cb = find_systf(name);
   return cb != NULL ? cb->systf.sysfunctype : 0;
}

unsigned vpi_func_size(ident_t name)
{
   c_callback *cb = find_systf(name);
   if (cb == NULL)
      return 32;

   switch (cb->systf.sysfunctype) {
   case vpiTimeFunc:
      return 64;
   case vpiSizedFunc:
   case vpiSizedSignedFunc:
      if (cb->systf.sizetf != NULL)
         return (*cb->systf.sizetf)(cb->systf.user_data);
      // Fall-through
   default:
      return 32;
   }
}
