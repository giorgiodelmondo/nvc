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

#ifndef _RT_SVA_H
#define _RT_SVA_H

#include "prim.h"
#include "rt/defs.h"

// Evaluation attempts of a SystemVerilog concurrent assertion.  This does
// not depend on the rest of the runtime: the caller builds the property in
// postfix order, then sets the values of the expressions and calls
// sva_step for each tick of the clock.

typedef struct _sva_prop sva_prop_t;

typedef struct {
   bool     pass;       // Otherwise the property failed
   unsigned count;      // Number of attempts which ended together
   uint64_t start;      // Time the first of these started
} sva_result_t;

sva_prop_t *sva_new(void);
void sva_free(sva_prop_t *p);
void sva_push(sva_prop_t *p, sva_node_t kind, int64_t min, int64_t max);
bool sva_finish(sva_prop_t *p);
void sva_set_values(sva_prop_t *p, unsigned word, uint64_t bits);
bool sva_step(sva_prop_t *p, uint64_t now, bool start);
void sva_kill(sva_prop_t *p);
unsigned sva_results(sva_prop_t *p, const sva_result_t **list);

#endif  // _RT_SVA_H
