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

// Calls functions written in C which are imported in SystemVerilog, see
// 1800-2023 section 35 and annex H

#include "util.h"

#define SVDPI_FUNC DLLEXPORT

#include "array.h"
#include "diag.h"
#include "hash.h"
#include "ident.h"
#include "jit/jit-ffi.h"
#include "jit/jit-priv.h"
#include "jit/jit.h"
#include "rt/model.h"
#include "rt/mspace.h"
#include "rt/structs.h"
#include "rt/varray.h"
#include "rt/vstring.h"
#include "tree.h"
#include "vlog/vlog-dpi.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"
#include "vpi/dpi-model.h"
#include "vpi/svdpi.h"
#include "vpi/vpi-model.h"
#include "vpi/vpi-priv.h"

#include <assert.h>
#include <ffi.h>
#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __MINGW32__
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

typedef struct {
   char *path;
   void *handle;
} dpi_library_t;

typedef struct {
   void *key;
   void *data;
} dpi_user_data_t;

// These are never freed as the C code may keep a pointer to one
typedef struct {
   ident_t            name;
   rt_scope_t        *instance;   // Or NULL for a package
   A(dpi_user_data_t) user;
} dpi_scope_t;

// Argument for an open array
typedef struct {
   dpi_type_t  type;
   size_t      elemsz;    // Number of bytes for an element in C
   int64_t     count;
   int         left;
   int         right;
   void       *data;
   size_t      size;      // Allocated size of the buffer
} dpi_open_t;

typedef union {
   uint64_t  word;
   int8_t    i8;
   int16_t   i16;
   int32_t   i32;
   int64_t   i64;
   double    real;
   float     shortreal;
   void     *pointer;
   ffi_arg   result;
} dpi_value_t;

typedef struct {
   dpi_type_t   type;
   bool         by_ref;
   size_t       count;     // Number of elements of an array of fixed size
   size_t       elemsz;
   void        *buffer;    // Storage for vectors and fixed size arrays
   dpi_value_t  value;     // Value which is passed by copy or reference
   void        *pointer;   // To the buffer or value
   dpi_open_t   open;
} dpi_arg_t;

typedef struct {
   vlog_node_t  where;
   void        *fn;
   ffi_cif      cif;
   dpi_type_t   result;
   dpi_scope_t *package;    // Scope if declared in a package
   dpi_scope_t *scope;      // That of the last call
   void        *context;
   rt_model_t  *model;
   unsigned     nargs;
   ffi_type   **types;
   void       **values;
   dpi_arg_t    args[0];
} dpi_func_t;

typedef struct {
   rt_model_t  *model;
   void        *context;
   dpi_scope_t *package;
   dpi_func_t  *func;
   dpi_scope_t *scope;     // Changed by svSetScope
} dpi_call_t;

typedef struct {
   hset_t *seen;
} dpi_check_t;

static A(dpi_library_t)  libraries;
static A(dpi_scope_t *)  scopes;
static hash_t           *functions;
static A(vlog_node_t)    imports;    // Called in the design
static dpi_call_t        call;
static bool              started;
static bool              skipped;

static void visit_import_cb(vlog_node_t v, void *context);

////////////////////////////////////////////////////////////////////////////////
// Shared libraries

static char *find_library_file(const char *name)
{
   file_info_t info;
   if (get_file_info(name, &info) && info.type == FILE_REGULAR)
      return realpath(name, NULL);

   LOCAL_TEXT_BUF tb = tb_new();
   tb_printf(tb, "%s." DLL_EXT, name);

   if (get_file_info(tb_get(tb), &info) && info.type == FILE_REGULAR)
      return realpath(tb_get(tb), NULL);

#ifdef __APPLE__
   // Often given the same name as on other systems
   tb_rewind(tb);
   tb_printf(tb, "%s.so", name);

   if (get_file_info(tb_get(tb), &info) && info.type == FILE_REGULAR)
      return realpath(tb_get(tb), NULL);
#endif

   return NULL;
}

#ifdef __MINGW32__
static void *open_library(const char *path)
{
   // Do not show a window for an invalid file
   const UINT mode = SetErrorMode(SEM_FAILCRITICALERRORS
                                  | SEM_NOOPENFILEERRORBOX);

   // Other libraries which are necessary are first searched in the same
   // directory
   prevent_quick_exit();

   HMODULE handle = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
   const DWORD error = GetLastError();

   SetErrorMode(mode);

   if (handle != NULL)
      return handle;

   diag_t *d = diag_new(DIAG_FATAL, NULL);
   diag_printf(d, "cannot load library %s", path);

   switch (error) {
   case ERROR_MOD_NOT_FOUND:
      diag_hint(d, NULL, "another library which it uses was not found in "
                "the same directory or in those of the PATH variable");
      break;
   case ERROR_PROC_NOT_FOUND:
      diag_hint(d, NULL, "a function which it uses does not exist in one of "
                "the other libraries or in the simulator");
      break;
   case ERROR_BAD_EXE_FORMAT:
      diag_hint(d, NULL, "the file is not a library for 64-bit Windows");
      break;
   default:
      diag_hint(d, NULL, "error code %lu", (unsigned long)error);
      break;
   }

   diag_emit(d);
   fatal_exit(EXIT_FAILURE);
}
#else
static void *open_library(const char *path)
{
   prevent_quick_exit();

   void *handle = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
   if (handle != NULL)
      return handle;

   const char *error = dlerror();

   diag_t *d = diag_new(DIAG_FATAL, NULL);
   diag_printf(d, "cannot load library %s", path);
   if (error != NULL)
      diag_hint(d, NULL, "%s", error);
   diag_emit(d);
   fatal_exit(EXIT_FAILURE);
}
#endif

void dpi_load_library(const char *name)
{
   char *path = find_library_file(name);
   if (path == NULL)
      fatal("cannot find library %s with functions written in C", name);

   for (int i = 0; i < libraries.count; i++) {
      if (strcmp(libraries.items[i].path, path) == 0) {
         free(path);
         return;
      }
   }

   const dpi_library_t lib = { .path = path, .handle = open_library(path) };
   APUSH(libraries, lib);
}

static void *find_function(const char *name)
{
   for (int i = 0; i < libraries.count; i++) {
#ifdef __MINGW32__
      void *fn = (void *)(uintptr_t)GetProcAddress(libraries.items[i].handle,
                                                   name);
#else
      void *fn = dlsym(libraries.items[i].handle, name);
#endif
      if (fn != NULL)
         return fn;
   }

   // Then the simulator, the C library and those loaded with --load
   (void)ffi_load_dll(NULL);
   return ffi_find_symbol(NULL, name);
}

////////////////////////////////////////////////////////////////////////////////
// Search for imported functions before the simulation starts

static void add_import(dpi_check_t *ctx, vlog_node_t where)
{
   if (!hset_contains(ctx->seen, where)) {
      hset_insert(ctx->seen, where);
      APUSH(imports, where);
   }
}

static void visit_package_decl(dpi_check_t *ctx, vlog_node_t d)
{
   if (hset_contains(ctx->seen, d))
      return;

   hset_insert(ctx->seen, d);
   vlog_visit(d, visit_import_cb, ctx);
}

static void visit_type(dpi_check_t *ctx, vlog_node_t type)
{
   // The methods of a class may be declared in a package

   vlog_node_t dt = vlog_get_type(type);
   if (dt != NULL && vlog_kind(dt) == V_CLASS_DECL)
      visit_package_decl(ctx, dt);
}

static void visit_import_cb(vlog_node_t v, void *context)
{
   dpi_check_t *ctx = context;

   switch (vlog_kind(v)) {
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (vlog_has_ref(v)) {
         vlog_node_t decl = vlog_ref(v);
         vlog_node_t where = vlog_dpi_call(decl);
         if (where != NULL)
            add_import(ctx, where);
         else if (vlog_flags(decl) & VLOG_F_PACKAGE)
            visit_package_decl(ctx, decl);
      }
      break;
   case V_REF:
      if (vlog_has_ref(v)) {
         vlog_node_t decl = vlog_ref(v);
         if (vlog_is_package_var(decl))
            visit_package_decl(ctx, decl);   // May have an initial value
      }
      break;
   case V_CLASS_NEW:
      visit_type(ctx, vlog_type(v));
      break;
   default:
      break;
   }
}

static void check_block(dpi_check_t *ctx, tree_t block)
{
   if (tree_decls(block) > 0) {
      tree_t hier = tree_decl(block, 0);
      if (tree_kind(hier) == T_HIER && tree_has_ref(hier)) {
         tree_t wrap = tree_ref(hier);
         if (tree_kind(wrap) == T_VERILOG)
            visit_package_decl(ctx, tree_vlog(wrap));
      }
   }

   const int nstmts = tree_stmts(block);
   for (int i = 0; i < nstmts; i++) {
      tree_t s = tree_stmt(block, i);
      if (tree_kind(s) == T_BLOCK)
         check_block(ctx, s);
   }
}

static void free_functions(void)
{
   // The nodes may be for another design now

   if (functions == NULL)
      return;

   const void *key;
   void *value;
   for (hash_iter_t it = HASH_BEGIN; hash_iter(functions, &it, &key, &value); ) {
      dpi_func_t *f = value;
      for (int i = 0; i < f->nargs; i++) {
         free(f->args[i].buffer);
         free(f->args[i].open.data);
      }
      free(f->types);
      free(f->values);
      free(f);
   }

   hash_free(functions);
   functions = NULL;
}

bool dpi_find_imports(tree_t top)
{
   free_functions();
   ARESIZE(imports, 0);
   started = true;

   dpi_check_t ctx = {
      .seen = hset_new(64),
   };

   check_block(&ctx, top);

   hset_free(ctx.seen);
   return imports.count > 0;
}

void dpi_check_imports(void)
{
   hset_t *missing = NULL;
   int nmissing = 0;

   for (int i = 0; i < imports.count; i++) {
      // The same function may be imported in more than one module
      vlog_node_t where = imports.items[i], decl = vlog_ref(where);
      ident_t name = vlog_ident(where);
      if (missing != NULL && hset_contains(missing, name))
         continue;
      else if (find_function(istr(name)) != NULL)
         continue;

      if (missing == NULL)
         missing = hset_new(16);

      hset_insert(missing, name);
      nmissing++;

      if (vlog_ident(decl) == name)
         error_at(vlog_loc(where), "imported C function %s was not found",
                  istr(name));
      else
         error_at(vlog_loc(where), "C function %s for %pQ was not found",
                  istr(name), vlog_ident(decl));
   }

   if (nmissing == 0)
      return;

   hset_free(missing);

   diag_t *d = diag_new(DIAG_FATAL, NULL);
   diag_printf(d, "%d imported C function%s not found", nmissing,
               nmissing > 1 ? "s were" : " was");

   for (int i = 0; i < libraries.count; i++)
      diag_hint(d, NULL, "searched library %s", libraries.items[i].path);

   if (libraries.count == 0)
      diag_hint(d, NULL, "use the $bold$--dpi-lib$$ option to load a library "
                "with %s", nmissing > 1 ? "these functions" : "this function");

   diag_emit(d);
   fatal_exit(EXIT_FAILURE);
}

bool dpi_calls_skipped(void)
{
   return skipped;
}

////////////////////////////////////////////////////////////////////////////////
// Conversion of values

static size_t element_bytes(const dpi_type_t *type)
{
   switch (type->kind) {
   case DPI_BYTE:
   case DPI_BIT:
   case DPI_LOGIC:     return 1;
   case DPI_SHORTINT:  return 2;
   case DPI_INT:       return 4;
   case DPI_SHORTREAL: return sizeof(float);
   case DPI_LONGINT:
   case DPI_REAL:      return 8;
   case DPI_STRING:
   case DPI_CHANDLE:   return sizeof(void *);
   case DPI_BIT_VEC:
      return SV_PACKED_DATA_NELEMS(type->width) * sizeof(svBitVecVal);
   case DPI_LOGIC_VEC:
      return SV_PACKED_DATA_NELEMS(type->width) * sizeof(svLogicVecVal);
   case DPI_VOID:
      break;
   }

   should_not_reach_here();
}

static bool is_fourstate(const dpi_type_t *type)
{
   return type->kind == DPI_LOGIC || type->kind == DPI_LOGIC_VEC;
}

static inline uint64_t width_mask(unsigned width)
{
   return width >= 64 ? ~UINT64_C(0) : (UINT64_C(1) << width) - 1;
}

static void value_to_c(const dpi_type_t *type, const uint64_t *abits,
                       const uint64_t *bbits, void *dst)
{
   // The pointers to the bits may be NULL if all of them are zero

   const uint64_t a = abits == NULL ? 0 : abits[0];

   switch (type->kind) {
   case DPI_BIT:
      *(svBit *)dst = a & 1;
      break;
   case DPI_LOGIC:
      *(svLogic *)dst = (a & 1) | (bbits == NULL ? 0 : (bbits[0] & 1) << 1);
      break;
   case DPI_BYTE:
      *(int8_t *)dst = a;
      break;
   case DPI_SHORTINT:
      *(int16_t *)dst = a;
      break;
   case DPI_INT:
      *(int32_t *)dst = a;
      break;
   case DPI_LONGINT:
      *(int64_t *)dst = a;
      break;
   case DPI_REAL:
      memcpy(dst, &a, sizeof(double));
      break;
   case DPI_SHORTREAL:
      {
         double value;
         memcpy(&value, &a, sizeof(double));
         *(float *)dst = value;
      }
      break;
   case DPI_STRING:
      *(const char **)dst = vstring_get(a, NULL);
      break;
   case DPI_CHANDLE:
      *(void **)dst = (void *)(uintptr_t)a;
      break;
   case DPI_BIT_VEC:
      {
         svBitVecVal *v = dst;
         for (unsigned i = 0; i < type->width; i += 32) {
            const uint64_t word = abits == NULL ? 0 : abits[i / 64];
            v[i / 32] = (word >> (i % 64)) & width_mask(type->width - i);
         }
      }
      break;
   case DPI_LOGIC_VEC:
      {
         svLogicVecVal *v = dst;
         for (unsigned i = 0; i < type->width; i += 32) {
            const uint64_t mask = width_mask(type->width - i);
            const uint64_t aword = abits == NULL ? 0 : abits[i / 64];
            const uint64_t bword = bbits == NULL ? 0 : bbits[i / 64];
            v[i / 32].aval = (aword >> (i % 64)) & mask;
            v[i / 32].bval = (bword >> (i % 64)) & mask;
         }
      }
      break;
   case DPI_VOID:
      should_not_reach_here();
   }
}

static void value_from_c(const dpi_type_t *type, const void *src,
                         uint64_t *abits, uint64_t *bbits)
{
   // Unused bits must be zero

   uint64_t a = 0, b = 0;

   switch (type->kind) {
   case DPI_BIT:
      a = *(const svBit *)src & 1;
      break;
   case DPI_LOGIC:
      a = *(const svLogic *)src & 1;
      b = (*(const svLogic *)src >> 1) & 1;
      break;
   case DPI_BYTE:
      a = *(const uint8_t *)src;
      break;
   case DPI_SHORTINT:
      a = *(const uint16_t *)src;
      break;
   case DPI_INT:
      a = *(const uint32_t *)src;
      break;
   case DPI_LONGINT:
   case DPI_REAL:
      a = *(const uint64_t *)src;
      break;
   case DPI_SHORTREAL:
      {
         const double value = *(const float *)src;
         memcpy(&a, &value, sizeof(double));
      }
      break;
   case DPI_STRING:
      {
         const char *str = *(const char *const *)src;
         a = str == NULL ? 0 : vstring_new(str, strlen(str));
      }
      break;
   case DPI_CHANDLE:
      a = (uintptr_t)*(void *const *)src;
      break;
   case DPI_BIT_VEC:
      {
         const svBitVecVal *v = src;
         for (unsigned i = 0; i < type->width; i += 64) {
            abits[i / 64] = v[i / 32];
            if (i + 32 < type->width)
               abits[i / 64] |= (uint64_t)v[i / 32 + 1] << 32;
            abits[i / 64] &= width_mask(type->width - i);
         }

         if (bbits != NULL)
            memset(bbits, '\0', ALIGN_UP(type->width, 64) / 8);
      }
      return;
   case DPI_LOGIC_VEC:
      {
         const svLogicVecVal *v = src;
         for (unsigned i = 0; i < type->width; i += 64) {
            const uint64_t mask = width_mask(type->width - i);
            abits[i / 64] = v[i / 32].aval;
            bbits[i / 64] = v[i / 32].bval;
            if (i + 32 < type->width) {
               abits[i / 64] |= (uint64_t)v[i / 32 + 1].aval << 32;
               bbits[i / 64] |= (uint64_t)v[i / 32 + 1].bval << 32;
            }
            abits[i / 64] &= mask;
            bbits[i / 64] &= mask;
         }
      }
      return;
   case DPI_VOID:
      should_not_reach_here();
   }

   *abits = a;
   if (bbits != NULL)
      *bbits = b;
}

static void get_planes(uint64_t *slot, size_t width, bool fourstate,
                       uint64_t **abits, uint64_t **bbits)
{
   // Vectors with more than 64 bits always have two pointers

   if (width > 64) {
      *abits = ((uint64_t **)slot)[0];
      *bbits = ((uint64_t **)slot)[1];
   }
   else {
      *abits = slot;
      *bbits = fourstate ? slot + 1 : NULL;
   }
}

static void new_planes(uint64_t *slot, size_t width, bool fourstate,
                       uint64_t **abits, uint64_t **bbits)
{
   // The words of a wide vector may be shared with other values so cannot
   // be changed

   if (width > 64) {
      const size_t bytes = ALIGN_UP(width, 64) / 8;
      uint64_t *new = jit_mspace_alloc(2 * bytes);
      memset(new, '\0', 2 * bytes);

      ((uint64_t **)slot)[0] = new;
      ((uint64_t **)slot)[1] = new + bytes / 8;
   }

   get_planes(slot, width, fourstate, abits, bbits);
}

static void slot_to_c(const dpi_type_t *type, uint64_t *slot, void *dst)
{
   uint64_t *abits, *bbits;
   get_planes(slot, type->width, is_fourstate(type), &abits, &bbits);
   value_to_c(type, abits, bbits, dst);
}

static void slot_from_c(const dpi_type_t *type, const void *src,
                        uint64_t *slot)
{
   uint64_t *abits, *bbits;
   new_planes(slot, type->width, is_fourstate(type), &abits, &bbits);
   value_from_c(type, src, abits, bbits);
}

static void copy_bits(uint64_t *dst, size_t dpos, const uint64_t *src,
                      size_t spos, size_t count)
{
   // The destination is zero

   if (src == NULL)
      return;

   while (count > 0) {
      const unsigned doff = dpos % 64, soff = spos % 64;
      const unsigned take = MIN(count, 64 - MAX(doff, soff));
      dst[dpos / 64] |=
         ((src[spos / 64] >> soff) & width_mask(take)) << doff;
      dpos += take;
      spos += take;
      count -= take;
   }
}

static size_t fixed_bit_offset(const dpi_arg_t *arg, size_t nth)
{
   // The element with the lowest index is the first in C while the bits of
   // the element on the left are the most significant ones

   if (arg->type.left <= arg->type.right)
      return (arg->count - nth - 1) * arg->type.width;
   else
      return nth * arg->type.width;
}

static void fixed_to_c(dpi_arg_t *arg, uint64_t *slot)
{
   const dpi_type_t *type = &(arg->type);
   const size_t nwords = ALIGN_UP(type->width, 64) / 64;

   uint64_t *abits, *bbits;
   get_planes(slot, arg->count * type->width, is_fourstate(type),
              &abits, &bbits);

   uint64_t *tmp LOCAL = xmalloc_array(nwords, 2 * sizeof(uint64_t));
   for (size_t i = 0; i < arg->count; i++) {
      const size_t pos = fixed_bit_offset(arg, i);
      memset(tmp, '\0', nwords * 2 * sizeof(uint64_t));
      copy_bits(tmp, 0, abits, pos, type->width);
      copy_bits(tmp + nwords, 0, bbits, pos, type->width);
      value_to_c(type, tmp, tmp + nwords, arg->buffer + i * arg->elemsz);
   }
}

static void fixed_from_c(dpi_arg_t *arg, uint64_t *slot)
{
   const dpi_type_t *type = &(arg->type);
   const size_t nwords = ALIGN_UP(type->width, 64) / 64;
   const size_t width = arg->count * type->width;

   uint64_t *abits, *bbits;
   new_planes(slot, width, is_fourstate(type), &abits, &bbits);

   if (width <= 64) {
      *abits = 0;
      if (bbits != NULL)
         *bbits = 0;
   }

   uint64_t *tmp LOCAL = xmalloc_array(nwords, 2 * sizeof(uint64_t));
   for (size_t i = 0; i < arg->count; i++) {
      const size_t pos = fixed_bit_offset(arg, i);
      value_from_c(type, arg->buffer + i * arg->elemsz, tmp, tmp + nwords);
      copy_bits(abits, pos, tmp, 0, type->width);
      if (is_fourstate(type))
         copy_bits(bbits, pos, tmp + nwords, 0, type->width);
   }
}

static uint64_t *array_element(const varray_t *a, const dpi_open_t *open,
                               int64_t nth)
{
   // The first element of a dynamic array is that on the left

   const int64_t pos =
      open->left <= open->right ? nth : open->count - nth - 1;
   const size_t stride = (a->layout & ARRAY_FOUR_STATE) ? 16 : 8;

   assert(ARRAY_SCALARS(a->layout) == 1);
   return (uint64_t *)(a->data + pos * stride);
}

static void open_to_c(dpi_arg_t *arg, uint64_t *slot)
{
   const varray_t *a = *(varray_t **)slot;
   dpi_open_t *open = &(arg->open);

   open->count = a == NULL ? 0 : a->count;
   if (a != NULL && a->fixed) {
      open->left  = a->left;
      open->right = a->right;
   }
   else {
      open->left  = 0;
      open->right = open->count - 1;
   }

   // Always have a valid pointer
   const size_t need = MAX(1, open->count) * open->elemsz;
   if (need > open->size) {
      free(open->data);
      open->data = xmalloc(need);
      open->size = need;
   }

   for (int64_t i = 0; i < open->count; i++)
      slot_to_c(&(open->type), array_element(a, open, i),
                open->data + i * open->elemsz);
}

static void open_from_c(dpi_arg_t *arg, uint64_t *slot)
{
   varray_t **var = (varray_t **)slot;
   dpi_open_t *open = &(arg->open);

   if (open->count == 0)
      return;

   varray_t *a = *var = varray_own(*var);

   for (int64_t i = 0; i < open->count; i++)
      slot_from_c(&(open->type), open->data + i * open->elemsz,
                  array_element(a, open, i));
}

////////////////////////////////////////////////////////////////////////////////
// Calls

static ffi_type *get_ffi_type(const dpi_type_t *type)
{
   switch (type->kind) {
   case DPI_VOID:
      return &ffi_type_void;
   case DPI_BIT:
   case DPI_LOGIC:
      return &ffi_type_uint8;
   case DPI_BYTE:
      return type->is_signed ? &ffi_type_sint8 : &ffi_type_uint8;
   case DPI_SHORTINT:
      return type->is_signed ? &ffi_type_sint16 : &ffi_type_uint16;
   case DPI_INT:
      return type->is_signed ? &ffi_type_sint32 : &ffi_type_uint32;
   case DPI_LONGINT:
      return type->is_signed ? &ffi_type_sint64 : &ffi_type_uint64;
   case DPI_REAL:
      return &ffi_type_double;
   case DPI_SHORTREAL:
      return &ffi_type_float;
   case DPI_STRING:
   case DPI_CHANDLE:
   case DPI_BIT_VEC:
   case DPI_LOGIC_VEC:
      return &ffi_type_pointer;
   }

   should_not_reach_here();
}

static dpi_scope_t *find_scope_by_name(ident_t name, rt_scope_t *instance)
{
   for (int i = 0; i < scopes.count; i++) {
      if (scopes.items[i]->name == name) {
         scopes.items[i]->instance = instance;   // From a new model
         return scopes.items[i];
      }
   }

   dpi_scope_t *s = xcalloc(sizeof(dpi_scope_t));
   s->name     = name;
   s->instance = instance;
   APUSH(scopes, s);
   return s;
}

static void bad_type(vlog_node_t where, const char *error)
{
   jit_msg(vlog_loc(where), DIAG_FATAL, "imported function %s cannot be "
           "called: %s", istr(vlog_ident(where)), error);
}

static void init_arg(dpi_arg_t *arg, vlog_node_t port)
{
   const char *error = vlog_dpi_type(vlog_type(port), &(arg->type));
   if (error != NULL)
      bad_type(port, error);
   else if (arg->type.width == 0)
      bad_type(port, "the width of an argument is not known");

   arg->by_ref = vlog_subkind(port) != V_PORT_INPUT;
   arg->elemsz = element_bytes(&(arg->type));

   switch (arg->type.array) {
   case DPI_OPEN:
      arg->open.type   = arg->type;
      arg->open.elemsz = arg->elemsz;
      arg->pointer     = &(arg->open);
      break;
   case DPI_FIXED:
      arg->count   = llabs(arg->type.left - arg->type.right) + 1;
      arg->buffer  = xcalloc(arg->count * arg->elemsz);
      arg->pointer = arg->buffer;
      break;
   case DPI_SCALAR:
      if (arg->type.kind == DPI_BIT_VEC || arg->type.kind == DPI_LOGIC_VEC)
         arg->pointer = arg->buffer = xcalloc(arg->elemsz);
      else
         arg->pointer = &(arg->value);
      break;
   }
}

static dpi_func_t *bind_function(vlog_node_t where)
{
   vlog_node_t decl = vlog_ref(where);
   const int nports = vlog_ports(decl);

   ident_t name = vlog_ident(where);
   void *fn = find_function(istr(name));
   if (fn == NULL) {
      // Plugins given with the run command are loaded after the initial
      // values are evaluated
      diag_t *d = diag_new(DIAG_FATAL, vlog_loc(where));
      diag_printf(d, "imported C function %s was not found", istr(name));
      diag_hint(d, NULL, "use the $bold$--dpi-lib$$ option to load a library "
                "with functions called before the start of the simulation");
      diag_emit(d);
      jit_abort_with_status(EXIT_FAILURE);
   }

   dpi_func_t *f = xcalloc_flex(sizeof(dpi_func_t), nports, sizeof(dpi_arg_t));
   f->where  = where;
   f->fn     = fn;
   f->nargs  = nports;
   f->types  = xcalloc_array(nports + 1, sizeof(ffi_type *));
   f->values = xcalloc_array(nports + 1, sizeof(void *));

   if (vlog_kind(decl) == V_FUNC_DECL && vlog_has_type(decl)) {
      const char *error = vlog_dpi_result(vlog_type(decl), &(f->result));
      if (error != NULL)
         bad_type(where, error);
   }

   for (int i = 0; i < nports; i++) {
      dpi_arg_t *arg = &(f->args[i]);
      init_arg(arg, vlog_port(decl, i));

      if (arg->by_ref || arg->pointer != &(arg->value)) {
         f->types[i]  = &ffi_type_pointer;
         f->values[i] = &(arg->pointer);
      }
      else {
         f->types[i]  = get_ffi_type(&(arg->type));
         f->values[i] = &(arg->value);
      }
   }

   // The result of a task is only used if it can be disabled
   ffi_type *rtype = vlog_kind(decl) == V_TASK_DECL
      ? &ffi_type_sint32 : get_ffi_type(&(f->result));

   if (ffi_prep_cif(&(f->cif), FFI_DEFAULT_ABI, nports, rtype,
                    f->types) != FFI_OK)
      jit_msg(vlog_loc(where), DIAG_FATAL, "cannot call C function %s",
              istr(name));

   if (vlog_flags(decl) & VLOG_F_PACKAGE) {
      vlog_node_t pack = vlog_package_of(decl);
      ident_t name = vlog_kind(pack) == V_PACKAGE
         ? vlog_ident2(pack) : ident_new("$unit");
      f->package = find_scope_by_name(name, NULL);
   }

   if (functions == NULL)
      functions = hash_new(64);

   hash_put(functions, where, f);
   return f;
}

static void get_result(dpi_func_t *f, const dpi_value_t *ret, uint64_t *slot)
{
   // Small integers are extended to the size of a register

   dpi_value_t value = *ret;

   switch (f->result.kind) {
   case DPI_BIT:
   case DPI_LOGIC:
   case DPI_BYTE:
      value.i8 = ret->result;
      break;
   case DPI_SHORTINT:
      value.i16 = ret->result;
      break;
   case DPI_INT:
      value.i32 = ret->result;
      break;
   default:
      break;
   }

   slot_from_c(&(f->result), &value, slot);
}

static inline void *get_arg_pointer(const jit_scalar_t *args, int nth)
{
   // This must match irgen_send_args

   const int max = JIT_MAX_ARGS - 2;
   if (nth < max)
      return args[nth].pointer;
   else
      return ((jit_scalar_t *)args[JIT_MAX_ARGS - 1].pointer)[nth - max].pointer;
}

void dpi_call_foreign(vlog_node_t where, jit_scalar_t *args)
{
   // The arguments are the node, the instance and then pointers to the
   // variables with the arguments and result

   if (!started) {
      // The initial values of variables are evaluated during elaboration but
      // not used
      skipped = true;
      return;
   }

   dpi_func_t *f = functions == NULL ? NULL : hash_get(functions, where);
   if (f == NULL)
      f = bind_function(where);

   const int first = 2;

   for (int i = 0; i < f->nargs; i++) {
      dpi_arg_t *arg = &(f->args[i]);
      uint64_t *slot = get_arg_pointer(args, first + i);

      switch (arg->type.array) {
      case DPI_OPEN:
         open_to_c(arg, slot);
         break;
      case DPI_FIXED:
         fixed_to_c(arg, slot);
         break;
      case DPI_SCALAR:
         slot_to_c(&(arg->type), slot, arg->pointer);
         break;
      }
   }

   call.model   = get_model_or_null();
   call.context = args[1].pointer;
   call.func    = f;
   call.scope   = f->package;

   dpi_value_t ret = {};
   ffi_call(&(f->cif), FFI_FN(f->fn), &ret, f->values);

   call.func = NULL;

   for (int i = 0; i < f->nargs; i++) {
      dpi_arg_t *arg = &(f->args[i]);
      if (!arg->by_ref)
         continue;

      uint64_t *slot = get_arg_pointer(args, first + i);

      switch (arg->type.array) {
      case DPI_OPEN:
         open_from_c(arg, slot);
         break;
      case DPI_FIXED:
         fixed_from_c(arg, slot);
         break;
      case DPI_SCALAR:
         slot_from_c(&(arg->type), arg->pointer, slot);
         break;
      }
   }

   if (f->result.kind != DPI_VOID)
      get_result(f, &ret, get_arg_pointer(args, first + f->nargs));
}

////////////////////////////////////////////////////////////////////////////////
// Access to vectors

const char *svDpiVersion(void)
{
   return "1800-2023";
}

svBit svGetBitselBit(const svBitVecVal *s, int i)
{
   return (s[i / 32] >> (i % 32)) & 1;
}

svLogic svGetBitselLogic(const svLogicVecVal *s, int i)
{
   const uint32_t a = s[i / 32].aval >> (i % 32);
   const uint32_t b = s[i / 32].bval >> (i % 32);
   return (a & 1) | ((b & 1) << 1);
}

static void put_bits(uint32_t *word, uint32_t value, int pos, int width)
{
   const uint32_t mask = SV_MASK(width) << pos;
   *word = (*word & ~mask) | ((value << pos) & mask);
}

void svPutBitselBit(svBitVecVal *d, int i, svBit s)
{
   put_bits(d + i / 32, s, i % 32, 1);
}

void svPutBitselLogic(svLogicVecVal *d, int i, svLogic s)
{
   put_bits(&(d[i / 32].aval), s, i % 32, 1);
   put_bits(&(d[i / 32].bval), s >> 1, i % 32, 1);
}

static uint32_t join_words(uint32_t low, uint32_t high, int pos, int width)
{
   // Do not depend on the second word if it does not have any of the bits
   const uint64_t both = low | (uint64_t)high << 32;
   return (both >> pos) & SV_MASK(width);
}

void svGetPartselBit(svBitVecVal *d, const svBitVecVal *s, int i, int w)
{
   if (w <= 0)
      return;

   const int pos = i % 32;
   s += i / 32;
   *d = join_words(s[0], pos + w > 32 ? s[1] : 0, pos, w);
}

void svGetPartselLogic(svLogicVecVal *d, const svLogicVecVal *s, int i, int w)
{
   if (w <= 0)
      return;

   const int pos = i % 32;
   const bool two = pos + w > 32;
   s += i / 32;

   const svLogicVecVal value = {
      .aval = join_words(s[0].aval, two ? s[1].aval : 0, pos, w),
      .bval = join_words(s[0].bval, two ? s[1].bval : 0, pos, w),
   };
   *d = value;
}

void svPutPartselBit(svBitVecVal *d, const svBitVecVal s, int i, int w)
{
   if (w <= 0)
      return;

   const int pos = i % 32, low = MIN(w, 32 - pos);
   d += i / 32;

   put_bits(d, s, pos, low);
   if (w > low)
      put_bits(d + 1, s >> low, 0, w - low);
}

void svPutPartselLogic(svLogicVecVal *d, const svLogicVecVal s, int i, int w)
{
   if (w <= 0)
      return;

   const int pos = i % 32, low = MIN(w, 32 - pos);
   d += i / 32;

   put_bits(&(d[0].aval), s.aval, pos, low);
   put_bits(&(d[0].bval), s.bval, pos, low);
   if (w > low) {
      put_bits(&(d[1].aval), s.aval >> low, 0, w - low);
      put_bits(&(d[1].bval), s.bval >> low, 0, w - low);
   }
}

////////////////////////////////////////////////////////////////////////////////
// Open arrays

static bool get_dimension(const svOpenArrayHandle h, int d, int *left,
                          int *right)
{
   const dpi_open_t *open = h;

   if (open == NULL || d < 0 || d > 1)
      return false;
   else if (d == 1) {
      *left  = open->left;
      *right = open->right;
   }
   else {
      *left  = open->type.width - 1;
      *right = 0;
   }

   return true;
}

int svLeft(const svOpenArrayHandle h, int d)
{
   int left, right;
   return get_dimension(h, d, &left, &right) ? left : 0;
}

int svRight(const svOpenArrayHandle h, int d)
{
   int left, right;
   return get_dimension(h, d, &left, &right) ? right : 0;
}

int svLow(const svOpenArrayHandle h, int d)
{
   // For an empty array the same result as $low in the source

   int left, right;
   if (!get_dimension(h, d, &left, &right))
      return 0;

   return svIncrement(h, d) < 0 ? left : right;
}

int svHigh(const svOpenArrayHandle h, int d)
{
   int left, right;
   if (!get_dimension(h, d, &left, &right))
      return 0;

   return svIncrement(h, d) < 0 ? right : left;
}

int svIncrement(const svOpenArrayHandle h, int d)
{
   int left, right;
   if (!get_dimension(h, d, &left, &right))
      return 0;
   else if (d == 1 && svSize(h, d) == 0)
      return -1;

   return left >= right ? 1 : -1;
}

int svSize(const svOpenArrayHandle h, int d)
{
   int left, right;
   if (!get_dimension(h, d, &left, &right))
      return 0;
   else if (d == 1)
      return ((const dpi_open_t *)h)->count;

   return left - right + 1;
}

int svDimensions(const svOpenArrayHandle h)
{
   return h == NULL ? 0 : 1;
}

void *svGetArrayPtr(const svOpenArrayHandle h)
{
   return h == NULL ? NULL : ((const dpi_open_t *)h)->data;
}

int svSizeOfArray(const svOpenArrayHandle h)
{
   const dpi_open_t *open = h;
   if (open == NULL)
      return 0;

   const int64_t bytes = open->count * open->elemsz;
   return bytes > INT_MAX ? 0 : bytes;
}

void *svGetArrElemPtr1(const svOpenArrayHandle h, int indx1)
{
   const dpi_open_t *open = h;
   if (open == NULL)
      return NULL;

   const int64_t pos = (int64_t)indx1 - svLow(h, 1);
   if (pos < 0 || pos >= open->count)
      return NULL;

   return open->data + pos * open->elemsz;
}

void *svGetArrElemPtr(const svOpenArrayHandle h, int indx1, ...)
{
   return svGetArrElemPtr1(h, indx1);   // Only one dimension
}

static void *check_element(const svOpenArrayHandle h, int index,
                           dpi_kind_t kind, const char *func)
{
   const dpi_open_t *open = h;
   if (open == NULL || open->type.kind != kind) {
      jit_msg(NULL, DIAG_WARN, "%s was called for an array with another type "
              "of elements", func);
      return NULL;
   }

   void *ptr = svGetArrElemPtr1(h, index);
   if (ptr == NULL)
      jit_msg(NULL, DIAG_WARN, "%s was called with index %d which is outside "
              "the range [%d:%d] of the array", func, index, open->left,
              open->right);

   return ptr;
}

svBit svGetBitArrElem1(const svOpenArrayHandle s, int indx1)
{
   const svBit *p = check_element(s, indx1, DPI_BIT, "svGetBitArrElem");
   return p == NULL ? sv_0 : *p;
}

svBit svGetBitArrElem(const svOpenArrayHandle s, int indx1, ...)
{
   return svGetBitArrElem1(s, indx1);
}

svLogic svGetLogicArrElem1(const svOpenArrayHandle s, int indx1)
{
   const svLogic *p = check_element(s, indx1, DPI_LOGIC, "svGetLogicArrElem");
   return p == NULL ? sv_x : *p;
}

svLogic svGetLogicArrElem(const svOpenArrayHandle s, int indx1, ...)
{
   return svGetLogicArrElem1(s, indx1);
}

void svPutBitArrElem1(const svOpenArrayHandle d, svBit value, int indx1)
{
   svBit *p = check_element(d, indx1, DPI_BIT, "svPutBitArrElem");
   if (p != NULL)
      *p = value;
}

void svPutBitArrElem(const svOpenArrayHandle d, svBit value, int indx1, ...)
{
   svPutBitArrElem1(d, value, indx1);
}

void svPutLogicArrElem1(const svOpenArrayHandle d, svLogic value, int indx1)
{
   svLogic *p = check_element(d, indx1, DPI_LOGIC, "svPutLogicArrElem");
   if (p != NULL)
      *p = value;
}

void svPutLogicArrElem(const svOpenArrayHandle d, svLogic value, int indx1, ...)
{
   svPutLogicArrElem1(d, value, indx1);
}

void svGetBitArrElem1VecVal(svBitVecVal *d, const svOpenArrayHandle s,
                            int indx1)
{
   const void *p = check_element(s, indx1, DPI_BIT_VEC,
                                 "svGetBitArrElemVecVal");
   if (p != NULL)
      memcpy(d, p, ((const dpi_open_t *)s)->elemsz);
}

void svGetBitArrElemVecVal(svBitVecVal *d, const svOpenArrayHandle s,
                           int indx1, ...)
{
   svGetBitArrElem1VecVal(d, s, indx1);
}

void svGetLogicArrElem1VecVal(svLogicVecVal *d, const svOpenArrayHandle s,
                              int indx1)
{
   const void *p = check_element(s, indx1, DPI_LOGIC_VEC,
                                 "svGetLogicArrElemVecVal");
   if (p != NULL)
      memcpy(d, p, ((const dpi_open_t *)s)->elemsz);
}

void svGetLogicArrElemVecVal(svLogicVecVal *d, const svOpenArrayHandle s,
                             int indx1, ...)
{
   svGetLogicArrElem1VecVal(d, s, indx1);
}

void svPutBitArrElem1VecVal(const svOpenArrayHandle d, const svBitVecVal *s,
                            int indx1)
{
   void *p = check_element(d, indx1, DPI_BIT_VEC, "svPutBitArrElemVecVal");
   if (p != NULL)
      memcpy(p, s, ((const dpi_open_t *)d)->elemsz);
}

void svPutBitArrElemVecVal(const svOpenArrayHandle d, const svBitVecVal *s,
                           int indx1, ...)
{
   svPutBitArrElem1VecVal(d, s, indx1);
}

void svPutLogicArrElem1VecVal(const svOpenArrayHandle d,
                              const svLogicVecVal *s, int indx1)
{
   void *p = check_element(d, indx1, DPI_LOGIC_VEC,
                           "svPutLogicArrElemVecVal");
   if (p != NULL)
      memcpy(p, s, ((const dpi_open_t *)d)->elemsz);
}

void svPutLogicArrElemVecVal(const svOpenArrayHandle d, const svLogicVecVal *s,
                             int indx1, ...)
{
   svPutLogicArrElem1VecVal(d, s, indx1);
}

////////////////////////////////////////////////////////////////////////////////
// Scopes

static dpi_scope_t *scope_of_instance(rt_scope_t *s)
{
   LOCAL_TEXT_BUF tb = tb_new();
   vpi_format_scope(s, tb);
   return find_scope_by_name(ident_new(tb_get(tb)), s);
}

svScope svGetScope(void)
{
   dpi_func_t *f = call.func;
   if (f == NULL)
      return NULL;
   else if (call.scope == NULL && call.model != NULL) {
      if (f->scope == NULL || f->context != call.context
          || f->model != call.model) {
         rt_scope_t *s = vpi_context_scope(call.model, call.context);
         if (s == NULL)
            return NULL;

         f->scope   = scope_of_instance(s);
         f->context = call.context;
         f->model   = call.model;
      }

      call.scope = f->scope;
   }

   return call.scope;
}

svScope svSetScope(const svScope scope)
{
   svScope last = svGetScope();
   call.scope = scope;
   return last;
}

const char *svGetNameFromScope(const svScope scope)
{
   return scope == NULL ? NULL : istr(((const dpi_scope_t *)scope)->name);
}

static rt_scope_t *find_instance(rt_scope_t *s, const char *name)
{
   if (s->kind == SCOPE_INSTANCE) {
      LOCAL_TEXT_BUF tb = tb_new();
      vpi_format_scope(s, tb);

      const size_t len = tb_len(tb);
      if (strncmp(tb_get(tb), name, len) != 0)
         return NULL;
      else if (name[len] == '\0')
         return s;
      else if (name[len] != '.')
         return NULL;
   }

   for (int i = 0; i < s->children.count; i++) {
      rt_scope_t *r = find_instance(s->children.items[i], name);
      if (r != NULL)
         return r;
   }

   return NULL;
}

svScope svGetScopeFromName(const char *scopeName)
{
   rt_model_t *m = get_model_or_null();
   if (scopeName == NULL || *scopeName == '\0' || m == NULL)
      return NULL;

   rt_scope_t *s = find_instance(root_scope(m), scopeName);
   if (s != NULL)
      return scope_of_instance(s);

   // Packages which have an imported function that was called
   for (int i = 0; i < scopes.count; i++) {
      dpi_scope_t *it = scopes.items[i];
      if (it->instance == NULL && strcmp(istr(it->name), scopeName) == 0)
         return it;
   }

   return NULL;
}

int svPutUserData(const svScope scope, void *userKey, void *userData)
{
   dpi_scope_t *s = scope;
   if (s == NULL || userKey == NULL)
      return -1;

   for (int i = 0; i < s->user.count; i++) {
      if (s->user.items[i].key == userKey) {
         s->user.items[i].data = userData;
         return 0;
      }
   }

   const dpi_user_data_t new = { userKey, userData };
   APUSH(s->user, new);
   return 0;
}

void *svGetUserData(const svScope scope, void *userKey)
{
   const dpi_scope_t *s = scope;
   for (int i = 0; s != NULL && i < s->user.count; i++) {
      if (s->user.items[i].key == userKey)
         return s->user.items[i].data;
   }

   return NULL;
}

int svGetCallerInfo(const char **fileName, int *lineNumber)
{
   if (call.func == NULL)
      return 0;

   // The first frame is for the import declaration
   jit_stack_trace_t *trace LOCAL = jit_stack_trace();
   if (trace->count < 2)
      return 0;

   const loc_t *loc = &(trace->frames[1].loc);
   if (loc_invalid_p(loc))
      return 0;

   if (fileName != NULL)
      *fileName = loc_file_str(loc);
   if (lineNumber != NULL)
      *lineNumber = loc->first_line;

   return 1;
}

int svIsDisabledState(void)
{
   return 0;
}

void svAckDisabledState(void)
{
}
