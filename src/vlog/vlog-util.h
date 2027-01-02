//
//  Copyright (C) 2024-2026 Nick Gasson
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

#ifndef _VLOG_UTIL_H
#define _VLOG_UTIL_H

#include "prim.h"

bool vlog_is_net(vlog_node_t v);
unsigned vlog_dimensions(vlog_node_t v);
// Type of an object or of the part which is left after some selects:
// this does not need new nodes so can be used when lowering
typedef struct {
   vlog_node_t decl;    // Declaration or data type or NULL if not known
   int         skip;    // Number of dimensions which were selected
   bool        slice;   // First dimension is that of a slice of a queue
} vlog_shape_t;

bool vlog_get_const(vlog_node_t v, int64_t *value);
int64_t vlog_must_be_const(vlog_node_t v);
bool vlog_is_const(vlog_node_t v);
bool vlog_is_fill(vlog_node_t v);
bool vlog_is_up(vlog_node_t v);
bool vlog_bounds(vlog_node_t v, int64_t *left, int64_t *right);
// Result of vlog_size if the number of bits cannot be represented
#define VLOG_SIZE_MAX UINT32_MAX

unsigned vlog_size(vlog_node_t v);
unsigned vlog_width(vlog_node_t v);
int64_t vlog_bits(vlog_node_t v);
bool vlog_is_type_query(vlog_systf_t subk);
unsigned vlog_enum_name_width(vlog_node_t v);
vlog_node_t vlog_slice(vlog_node_t v, unsigned low, unsigned width);
unsigned vlog_total_elements(vlog_node_t decl);
int vlog_unpacked_dims(vlog_node_t v);
vlog_node_t vlog_value_type(vlog_node_t v);
vlog_node_t vlog_pattern_type(vlog_node_t v);
vlog_node_t vlog_queue_type(vlog_shape_t s, const loc_t *loc);
void vlog_add_type_dimensions(vlog_node_t v, vlog_node_t dims);
bool vlog_type_query(vlog_node_t v, int64_t *result);
bool vlog_is_signed(vlog_node_t v);
bool vlog_is_real(vlog_node_t v);
bool vlog_is_string(vlog_node_t v);
bool vlog_is_literal_concat(vlog_node_t v);
bool vlog_is_string_char(vlog_node_t v);
bool vlog_is_string_update(vlog_node_t v);
bool vlog_is_dynamic(vlog_node_t v);
bool vlog_is_array_update(vlog_node_t v);
bool vlog_is_spread(vlog_node_t type, vlog_node_t v);
void vlog_expand_dimensions(vlog_node_t v);
bool vlog_is_dynamic_dim(vlog_node_t dim);
bool vlog_has_dynamic_dims(vlog_node_t v);
bool vlog_has_handles(vlog_node_t v);
bool vlog_is_handle_object(vlog_node_t v);
unsigned vlog_member_offset(vlog_node_t type, vlog_node_t member);
vlog_shape_t vlog_shape_of(vlog_node_t v);
vlog_shape_t vlog_shape_elem(vlog_shape_t s);
vlog_node_t vlog_shape_dim(vlog_shape_t s, int nth);
vlog_node_t vlog_shape_leaf(vlog_shape_t s);
unsigned vlog_shape_width(vlog_shape_t s);
int vlog_shape_unpacked(vlog_shape_t s);
bool vlog_shape_dynamic(vlog_shape_t s);
bool vlog_is_assoc_dim(vlog_node_t dim);
bool vlog_is_key_type(vlog_node_t type);
vlog_node_t vlog_dynamic_default(vlog_node_t v);
vlog_node_t vlog_assoc_dim(vlog_node_t v);
bool vlog_same_keys(vlog_node_t a, vlog_node_t b);
bool vlog_has_assoc_select(vlog_node_t v);
void vlog_dimension_name(vlog_node_t r, text_buf_t *tb);
bool vlog_is_queue(vlog_node_t v);
bool vlog_is_chandle(vlog_node_t v);
vlog_node_t vlog_dpi_call(vlog_node_t v);
bool vlog_is_queue_method(vlog_node_t v);
bool vlog_is_blocking_method(vlog_node_t v);
vlog_node_t vlog_method_target(vlog_node_t v);
bool vlog_may_suspend(vlog_node_t v);
bool vlog_is_check(vlog_node_t v);
bool vlog_has_samples(vlog_node_t d);
bool vlog_is_static_init(vlog_node_t d);
unsigned vlog_static_locals(vlog_node_t tf, vlog_node_t **list);
bool vlog_is_element(vlog_node_t v);
bool vlog_is_ref_port(vlog_node_t v);
vlog_node_t vlog_type_of(vlog_node_t v);
bool vlog_type_match(vlog_node_t a, vlog_node_t b);
bool vlog_has_type_keys(vlog_node_t v);
vlog_node_t vlog_find_type_key(vlog_node_t v, vlog_node_t dt, int skip);
void vlog_type_name(vlog_node_t type, text_buf_t *tb);
vlog_node_t vlog_split_array_type(vlog_node_t type, int ndims, vlog_node_t to);
bool vlog_is_array(vlog_node_t v);
int vlog_max_selects(vlog_node_t v);
bool is_top_level(vlog_node_t v);
bool is_data_type(vlog_node_t v);
bool is_dependent_type(vlog_node_t v);
bool vlog_is_interface_type(vlog_node_t v);
bool vlog_same_declaration(vlog_node_t a, vlog_node_t b);
bool vlog_is_unresolved_name(vlog_node_t v);
bool is_twostate_type(vlog_node_t dt);
bool vlog_has_type_params(vlog_node_t v);
bool vlog_has_unpacked_dims(vlog_node_t dt);
bool vlog_make_packed_array(vlog_node_t v, vlog_node_t elem);
vlog_node_t vlog_element_type(vlog_node_t dt, unsigned nth);
vlog_node_t vlog_array_elem_type(vlog_node_t v);
bool is_implicit_data_type(vlog_node_t v);
bool is_net_data_type(vlog_node_t dt);
vlog_node_t vlog_longest_static_prefix(vlog_node_t v);
bool vlog_watch_array(vlog_node_t v);
bool vlog_is_event_member(vlog_node_t v);
bool vlog_waits_for_objects(vlog_node_t v);
bool vlog_equal_node(vlog_node_t a, vlog_node_t b);
uint32_t vlog_hash_node(vlog_node_t v);
vlog_node_t vlog_get_type(vlog_node_t v);
bool vlog_check_type_kind(vlog_node_t param, vlog_node_t type,
                          const loc_t *loc);
vlog_node_t vlog_scale_delay(vlog_node_t v, uint64_t unit, uint64_t prec);
vlog_node_t vlog_get_dim(vlog_node_t v, int n);
tree_t vlog_walk_mod_refs(vlog_node_t v, tree_t where);
bool vlog_scope_has_mod_ref(vlog_node_t v, tree_t where);
tree_t vlog_find_block(tree_t where, ident_t id);
tree_t vlog_find_first_block(tree_t where, vlog_node_t v);
bool vlog_is_upward_call(vlog_node_t v);
ident_t vlog_mod_ref_name(vlog_node_t v);
bool vlog_is_interface(vlog_node_t v);
vlog_node_t vlog_block_body(tree_t where);
#define VLOG_NO_INDEX INT64_MIN

unsigned vlog_path_terminal(vlog_node_t v, int64_t *left, int64_t *right);
void vlog_condition_text(vlog_node_t v, text_buf_t *tb);
vlog_node_t vlog_find_interface_port(tree_t where, ident_t id, int *nth);
vlog_node_t vlog_body_interface_port(vlog_node_t body, ident_t id, int *nth);
vlog_node_t vlog_package_of(vlog_node_t d);
ident_t vlog_package_unit(vlog_node_t pack);
bool vlog_is_package_var(vlog_node_t d);
bool vlog_has_package_vars(vlog_node_t pack);
vlog_node_t vlog_base_class(vlog_node_t class);
bool vlog_is_derived(vlog_node_t class, vlog_node_t base);
vlog_node_t vlog_class_member(vlog_node_t class, ident_t id,
                              vlog_node_t *owner);
bool vlog_has_objects(vlog_node_t v);
ident_t vlog_instance_value_name(void);
bool vlog_is_instance_value(vlog_node_t v);
bool vlog_is_virtual_ref(vlog_node_t v);
bool vlog_is_virtual_init(vlog_node_t v);
bool vlog_is_virtual_type(vlog_node_t v);
hset_t *vlog_virtual_prefixes(vlog_node_t v);
vlog_node_t vlog_virtual_scope(vlog_node_t type);
vlog_node_t vlog_virtual_member(vlog_node_t type, ident_t id);
vlog_node_t vlog_modport_entry(vlog_node_t type, ident_t id,
                               vlog_node_t *modport);
int vlog_virtual_slot(vlog_node_t scope, ident_t id);
bool vlog_same_interface(vlog_node_t type, vlog_node_t scope,
                         vlog_node_t *diff);
bool vlog_virtual_match(vlog_node_t a, vlog_node_t b);
bool vlog_is_package_block(tree_t block);
int64_t vlog_pack_time_scale(uint64_t unit, uint64_t precision);
void vlog_unpack_time_scale(int64_t value, int64_t *unit, int64_t *precision);

#define CANNOT_HANDLE(v) do {                                           \
      fatal_at(vlog_loc(v), "cannot handle %pK in %s" ,                 \
               v, __FUNCTION__);                                        \
   } while (0)

#endif  // _VLOG_UTIL_H
