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

#ifndef _VPI_MODEL_H
#define _VPI_MODEL_H

#include "prim.h"
#include "jit/jit.h"

typedef unsigned int  PLI_UINT32;
typedef int           PLI_INT32;
typedef PLI_UINT32   *vpiHandle;

// The arguments of a system task call are passed in groups of three
// slots each: the size in bits followed by the value and unknown bits,
// or one of these codes in place of the size
typedef enum {
   VPI_ARG_REAL   = -1,
   VPI_ARG_SIGNAL = -2,   // Followed by the signal and the offset into it
   VPI_ARG_NONE   = -3,   // Not evaluated by this call
   VPI_ARG_DEFER  = -4,   // Followed by a closure which makes the call again
   VPI_ARG_RANGE  = -5,   // A bit select with an index that is out of range
} vpi_arg_kind_t;

// Tasks such as $strobe which run at the end of the time step are called
// twice.  The first call passes a closure in an extra group before the
// other arguments, and the value of any argument that depends on local
// variables.  The closure evaluates the others and makes the second call.
typedef enum {
   VPI_DEFER_NONE,
   VPI_DEFER_STROBE,
   VPI_DEFER_MONITOR,        // Only one of these is active
   VPI_DEFER_FILE_MONITOR,
} vpi_defer_t;

// Slots before the first argument: the context of the caller
#define VPI_ARG_FIRST 1

vpi_context_t *vpi_context_new(void);
void vpi_context_initialise(vpi_context_t *c, tree_t top, rt_model_t *model,
                            jit_t *jit, int argc, char **argv);
void vpi_set_plusargs(vpi_context_t *c, int argc, char **argv);
void vpi_context_free(vpi_context_t *c);

vpiHandle vpi_bind_foreign(ident_t name, vlog_node_t where);
void vpi_call_foreign(vpiHandle handle, jit_scalar_t *args, tlab_t *tlab);
void vpi_fetch_output(vlog_node_t where, jit_scalar_t *args, tlab_t *tlab);
bool vpi_is_systf(ident_t name);
PLI_INT32 vpi_func_type(ident_t name);
unsigned vpi_func_size(ident_t name);
bool vpi_is_output_arg(ident_t name, int nth);
vpi_defer_t vpi_get_defer(ident_t name);

#endif  // _VPI_MODEL_H
