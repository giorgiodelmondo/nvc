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

#ifndef _RT_VSTRING_H
#define _RT_VSTRING_H

#include "prim.h"
#include "rt/defs.h"

// The value of a SystemVerilog string variable is the number of an entry
// in a table where each different string is stored only once so two
// strings are equal if they have the same number.  The empty string is
// always zero.
typedef uint32_t vstring_t;

vstring_t vstring_new(const char *str, size_t len);
const char *vstring_get(vstring_t id, size_t *len);

// Implementation of the string operation in the intermediate code
int64_t x_string_op(vstring_op_t op, const jit_scalar_t *args);

#endif  // _RT_VSTRING_H
