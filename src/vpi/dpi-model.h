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

#ifndef _DPI_MODEL_H
#define _DPI_MODEL_H

#include "prim.h"
#include "jit/jit.h"

// Add a library which is searched for the functions imported in Verilog
void dpi_load_library(const char *name);

// Find the imported functions which are called in the design, must be called
// before the model is created.  Returns false if there are none.
bool dpi_find_imports(tree_t top);

// Stop with an error if one of these functions does not exist
void dpi_check_imports(void);

// True if there were calls before that which had no effect
bool dpi_calls_skipped(void);

void dpi_call_foreign(vlog_node_t where, jit_scalar_t *args);

#endif  // _DPI_MODEL_H
