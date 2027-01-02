//
//  Copyright (C) 2022-2026 Nick Gasson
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

#ifndef _VLOG_PHASE_H
#define _VLOG_PHASE_H

#include "prim.h"

void vlog_preprocess(text_buf_t *tb, bool precise);
vlog_node_t vlog_parse(void);
void vlog_pending_files(char *const *files, int count);
void vlog_check(vlog_node_t v);
void vlog_check_enum_range(vlog_node_t v, bool elaborated);
bool vlog_seen_before(vlog_node_t v);
void vlog_check_enum_port(vlog_node_t port, vlog_node_t value, const loc_t *loc);
void vlog_dump(vlog_node_t v, int indent);
void vlog_simp(vlog_node_t mod);
void vlog_trans(vlog_node_t mod, tree_t out);
void vlog_lower_udp(mir_unit_t *mu, object_t *obj);
void vlog_lower_block(mir_context_t *mc, ident_t parent, tree_t b);
void vlog_lower_instance(mir_context_t *mc, vlog_node_t body, ident_t parent,
                         tree_t trans);
bool vlog_order_named_args(vlog_node_t v, vlog_node_t sub);
mir_unit_t *vlog_lower_thunk(mir_context_t *mc, ident_t parent, vlog_node_t v);
void vlog_apply_bind(vlog_node_t mod, vlog_node_t bind);
vlog_node_t vlog_specialise(vlog_node_t mod, vlog_node_t *inst);
void vlog_bind_patterns(vlog_node_t v);
vlog_node_t vlog_bind_connection(vlog_node_t v, vlog_node_t port);
vlog_node_t vlog_new_instance(vlog_node_t mod, vlog_node_t inst, ident_t id);
vlog_node_t vlog_generate_instance(vlog_node_t v, vlog_node_t genvar,
                                   int32_t value, ident_t prefix);
void vlog_fold(vlog_node_t mod, mir_context_t *mc, jit_t *j);
vlog_node_t vlog_simp_readmem(vlog_node_t v);
bool vlog_fold_value(vlog_node_t v, mir_context_t *mc, jit_t *j,
                     int64_t *value);

typedef enum {
   VLOG_PARAM_CONST,      // Has a value
   VLOG_PARAM_DEPENDENT,  // Depends on a parameter of a module
   VLOG_PARAM_ERROR,
} vlog_param_state_t;

void vlog_fold_tools(mir_context_t *mc, jit_t *j);
vlog_param_state_t vlog_fold_param(vlog_node_t v);
bool vlog_finish_unit(vlog_node_t v);
bool vlog_fold_message(vlog_node_t call, mir_context_t *mc, jit_t *j,
                       const char *scope, text_buf_t *tb);

typedef struct _vlog_drivers vlog_drivers_t;

vlog_drivers_t *vlog_drivers_new(mir_context_t *mc, jit_t *j);
void vlog_drivers_free(vlog_drivers_t *vd);
void vlog_drivers_add(vlog_drivers_t *vd, vlog_node_t body);
void vlog_drivers_remove(vlog_drivers_t *vd, vlog_node_t body);
void vlog_drivers_add_port(vlog_drivers_t *vd, vlog_node_t map);

#endif  // _VLOG_PHASE_H
