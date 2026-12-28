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

#ifndef _RT_VARRAY_H
#define _RT_VARRAY_H

#include "prim.h"
#include "rt/defs.h"
#include "rt/vassoc.h"
#include "util.h"

// The value of a SystemVerilog dynamic array or queue is the address of
// one of these objects in the garbage collected heap or zero if it is
// empty.  The elements are contiguous and each is one or more scalars of
// eight bytes or sixteen bytes for a four-state vector.  The first three
// fields are read by the code for an element select.
//
// Copying the value only sets the shared flag.  The next operation which
// changes the array through one of the copies makes a new object: this is
// done here as limit is zero then.  An object which is not shared is only
// referenced by one variable.
//
// An associative array is the same object without the contiguous elements.

typedef struct _varray varray_t;

typedef struct {
   vassoc_t   *map;
   int64_t     key;       // Type of the keys, see ASSOC_KEY
   const char *init;      // Value of a new element or null if it is zero
   const char *def;       // Default value in an assignment pattern
   char       *owned;     // Result of the last ASSOC_OWN operation
} assoc_t;

struct _varray {
   char          *data;      // First element
   int64_t        count;     // Number of elements
   int64_t        limit;     // Number which can be written directly
   char          *base;      // Start of the buffer
   size_t         size;      // Number of bytes in the buffer
   int64_t        layout;    // See ARRAY_LAYOUT
   const int64_t *table;     // Arrays inside each vector
   sig_shared_t  *watch;     // Event which is triggered by a change
   uint32_t       pins;      // Number of references to elements
   bool           shared;
   bool           fixed;     // The bounds below are valid
   int32_t        left;      // Of the array an argument was copied from
   int32_t        right;
   assoc_t       *assoc;     // Null for a dynamic array or queue
};

// Implementation of the array operations in the intermediate code
void x_array_op(array_op_t op, jit_scalar_t *args);

// Returns a copy if the object may be used by more than one variable
varray_t *varray_own(varray_t *a);

void varray_format_key(const varray_t *a, uint64_t key, text_buf_t *tb);

#endif  // _RT_VARRAY_H
