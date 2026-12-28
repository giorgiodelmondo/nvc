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

#ifndef _VLOG_DPI_H
#define _VLOG_DPI_H

#include "prim.h"

// Representation of the arguments and result of functions which are
// implemented in C, see 1800-2023 section 35 and annex H

typedef enum {
   DPI_VOID,
   DPI_BYTE,
   DPI_SHORTINT,
   DPI_INT,
   DPI_LONGINT,
   DPI_BIT,
   DPI_LOGIC,
   DPI_REAL,
   DPI_SHORTREAL,
   DPI_STRING,
   DPI_CHANDLE,
   DPI_BIT_VEC,
   DPI_LOGIC_VEC,
} dpi_kind_t;

typedef enum {
   DPI_SCALAR,
   DPI_FIXED,    // Unpacked array with constant bounds
   DPI_OPEN,     // Array with the bounds of the actual
} dpi_array_t;

typedef struct {
   dpi_kind_t   kind;        // Type of the elements for an array
   dpi_array_t  array;
   bool         is_signed;
   unsigned     width;       // Zero if this is not known yet
   int64_t      left;        // Bounds of an array with fixed size
   int64_t      right;
} dpi_type_t;

#define DPI_MAX_ARGS 1000

// Returns a description of the problem if the type cannot be used or NULL
const char *vlog_dpi_type(vlog_node_t v, dpi_type_t *dt);
const char *vlog_dpi_result(vlog_node_t v, dpi_type_t *dt);

#endif  // _VLOG_DPI_H
