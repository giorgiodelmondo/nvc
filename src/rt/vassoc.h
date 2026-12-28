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

#ifndef _RT_VASSOC_H
#define _RT_VASSOC_H

#include "prim.h"
#include "rt/defs.h"

// Sorted map from the keys of a SystemVerilog associative array to its
// elements.  Everything is in the garbage collected heap.  An element does
// not move until it is removed.
//
// A key is one word whose unsigned order is the order of the keys, the
// number of a string, or the address of a wide_key_t.

typedef struct _vassoc vassoc_t;

typedef struct {
   uint64_t nwords;       // The last one is not zero for a wildcard index
   uint64_t words[];      // The first has the least significant bits
} wide_key_t;

typedef struct {
   uint32_t chunk;
   uint32_t pos;
} assoc_iter_t;

typedef enum {
   ASSOC_FIRST_KEY,
   ASSOC_LAST_KEY,
   ASSOC_NEXT_KEY,
   ASSOC_PREV_KEY,
} assoc_dir_t;

vassoc_t *vassoc_new(array_key_t kind, size_t elemsz);
char *vassoc_find(vassoc_t *m, uint64_t key);
char *vassoc_insert(vassoc_t *m, uint64_t key);
bool vassoc_remove(vassoc_t *m, uint64_t key, bool reuse);
bool vassoc_step(vassoc_t *m, assoc_dir_t dir, uint64_t *key);
bool vassoc_next(const vassoc_t *m, assoc_iter_t *it, uint64_t *key,
                 char **elem);
bool vassoc_same_key(const vassoc_t *m, uint64_t a, uint64_t b);

#endif  // _RT_VASSOC_H
