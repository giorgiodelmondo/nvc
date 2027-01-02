//
//  Copyright (C) 2025  Nick Gasson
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

#ifndef _VLOG_SYMTAB_H
#define _VLOG_SYMTAB_H

#include "prim.h"
#include "vlog/vlog-node.h"

typedef struct _vlog_scope vlog_scope_t;

vlog_symtab_t *vlog_symtab_new(void);
void vlog_symtab_free(vlog_symtab_t *st);

void vlog_symtab_push(vlog_symtab_t *st, vlog_node_t v);
void vlog_symtab_pop(vlog_symtab_t *st);
void vlog_symtab_resolve(vlog_symtab_t *st);
vlog_scope_t *vlog_symtab_scope(vlog_symtab_t *st);
vlog_scope_t *vlog_symtab_switch(vlog_symtab_t *st, vlog_scope_t *s);
vlog_scope_t *vlog_symtab_nested(vlog_symtab_t *st, vlog_scope_t *parent);
vlog_scope_t *vlog_symtab_reopen(vlog_symtab_t *st, vlog_node_t pack);
void vlog_symtab_store(vlog_scope_t *s, vlog_node_t container, ident_t qual);
void vlog_symtab_leave(vlog_symtab_t *st, vlog_scope_t *s, bool open);
void vlog_symtab_bind(vlog_symtab_t *st, ident_t name, vlog_node_t v);
void vlog_symtab_put_global(vlog_symtab_t *st, ident_t name, vlog_node_t v);
void vlog_symtab_initial_value(vlog_symtab_t *st, vlog_node_t value);
void vlog_symtab_set_implicit(vlog_symtab_t *st, vlog_net_kind_t kind);

void vlog_symtab_lookup(vlog_symtab_t *st, vlog_node_t v);
void vlog_symtab_put(vlog_symtab_t *st, vlog_node_t v);
void vlog_symtab_put_specparam(vlog_symtab_t *st, vlog_node_t v);
ident_t vlog_symtab_block_name(vlog_symtab_t *st, unsigned nth);
void vlog_symtab_used(vlog_symtab_t *st, ident_t name, const loc_t *loc);
void vlog_symtab_check_use(vlog_symtab_t *st, ident_t name, const loc_t *loc,
                           bool is_subr, bool whole_scope);
void vlog_symtab_put_label(vlog_symtab_t *st, vlog_node_t b);
void vlog_symtab_put_block(vlog_symtab_t *st, vlog_node_t b, vlog_node_t group);
void vlog_symtab_poison(vlog_symtab_t *st, ident_t name);
void vlog_symtab_put_skipped(vlog_symtab_t *st, ident_t name, const char *what);
void vlog_symtab_open(vlog_symtab_t *st, vlog_node_t v);
vlog_node_t vlog_symtab_own_package(vlog_symtab_t *st, ident_t name);
void vlog_symtab_import(vlog_symtab_t *st, vlog_node_t v);

void vlog_symtab_suppress(vlog_symtab_t *st);

typedef struct {
   loc_t  loc;
   char  *text;
} vlog_missing_t;

vlog_missing_t *vlog_symtab_defer_missing(vlog_symtab_t *st,
                                          vlog_missing_t *m);

vlog_node_t vlog_symtab_query(vlog_symtab_t *st, ident_t name);
vlog_node_t vlog_symtab_query_unit(vlog_symtab_t *st, ident_t name);
vlog_node_t vlog_symtab_query_package(vlog_symtab_t *st, vlog_node_t pack,
                                      ident_t name);
vlog_node_t vlog_symtab_query_scope(vlog_symtab_t *st, vlog_node_t scope,
                                    ident_t name);
bool vlog_symtab_imported(vlog_symtab_t *st, vlog_node_t pack);
bool vlog_symtab_in_package(vlog_symtab_t *st);

vlog_node_t vlog_symtab_subr(vlog_symtab_t *st);
bool vlog_symtab_inside(vlog_symtab_t *st, vlog_node_t v);
vlog_node_t vlog_symtab_module(vlog_symtab_t *st);
bool vlog_symtab_in_outer_scope(vlog_symtab_t *st, vlog_node_t v);
vlog_node_t vlog_symtab_static_scope(vlog_symtab_t *st);
vlog_node_t vlog_symtab_declaring_scope(vlog_symtab_t *st, vlog_node_t v);
ident_t vlog_symtab_qualified(vlog_symtab_t *st);
ident_t vlog_symtab_static_name(vlog_symtab_t *st);
vlog_node_t vlog_symtab_scope_class(vlog_symtab_t *st);
vlog_node_t vlog_symtab_class(vlog_symtab_t *st, unsigned nth);

#endif  // _VLOG_SYMTAB
