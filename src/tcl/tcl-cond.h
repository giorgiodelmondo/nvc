//
//  Copyright (C) 2026  Nick Gasson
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

#ifndef _TCL_COND_H
#define _TCL_COND_H

#include "prim.h"

typedef enum {
   COND_MEMORY,      // Elements as stored in a signal or a VHDL variable
   COND_TWOSTATE,    // Verilog variable of a process
   COND_FOURSTATE,
   COND_DIGITS,      // Verilog parameter
   COND_REAL,
} cond_storage_t;

typedef struct {
   type_t          type;       // NULL for Verilog logic
   vlog_node_t     vtype;      // Data type of a Verilog object
   cond_storage_t  storage;
   const void     *ptr;
   bool            indirect;   // Location of a pointer to the elements
   unsigned        width;      // Number of elements
   unsigned        size;       // Bytes in each element
   char           *digits;
   double          real;
   rt_signal_t    *signal;
   unsigned        offset;
} cond_object_t;

// Reports an error with tcl_error if there is no such object
typedef bool (*cond_resolve_fn_t)(tcl_shell_t *sh, const char *name,
                                  cond_object_t *obj, void *ctx);

cond_t *cond_parse(tcl_shell_t *sh, const char *text);
bool cond_bind(tcl_shell_t *sh, cond_t *c, cond_resolve_fn_t fn, void *ctx);
bool cond_eval(const cond_t *c, rt_model_t *m, bool events);
bool cond_has_event(const cond_t *c);
void cond_free(cond_t *c);

const char *scan_extended_name(const char *str);

#endif  // _TCL_COND_H
