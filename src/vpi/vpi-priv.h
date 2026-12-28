//
//  Copyright (C) 2024  Nick Gasson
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

#ifndef _VPI_PRIV_H
#define _VPI_PRIV_H

#define PLI_DLLISPEC

#include "prim.h"
#include "vpi/vpi_user.h"

const char *vpi_type_str(PLI_INT32 type);
const char *vpi_method_str(PLI_INT32 type);
const char *vpi_property_str(PLI_INT32 property);
const char *vpi_op_type_str(PLI_INT32 subtype);

__attribute__((format(printf, 3, 4)))
void vpi_error(PLI_INT32 sev, const loc_t *loc, const char *fmt, ...);

__attribute__((format(printf, 2, 3)))
void vpi_trace(const char *func, const char *fmt, ...);

typedef struct {
   rt_signal_t *signal;
   uint32_t     offset;
   vlog_node_t  decl;
   int64_t      low;        // Lowest and highest address
   int64_t      high;
   unsigned     per_addr;   // Words at each address
   unsigned     width;
   uint8_t     *bits;       // Copy of the whole memory
} vpi_memory_t;

bool vpi_open_memory(vpiHandle handle, vpi_memory_t *mem);
void vpi_close_memory(vpi_memory_t *mem, bool write);
void vpi_put_word(vpi_memory_t *mem, int64_t addr, unsigned nth,
                  const uint64_t *abits, const uint64_t *bbits);
void vpi_get_word(vpi_memory_t *mem, int64_t addr, unsigned nth,
                  uint64_t *abits, uint64_t *bbits);

const char *vpi_find_plusarg(const char *prefix, size_t len);

rt_scope_t *vpi_find_name(const char *path, tree_t *decl);

void vpi_dump_file(const char *name);
void vpi_dump_vars(int levels, const char *path);
void vpi_dump_enable(bool enable);
void vpi_dump_all(void);
void vpi_dump_limit(uint64_t limit);
void vpi_dump_flush(void);
void vpi_dump_free(void);

void vpi_enable_monitor(bool enable);
void vpi_close_monitors(PLI_INT32 fd);

void vpi_register_builtins(void);
void vpi_reset_builtins(void);
void vpi_clear_error(void);
void vpi_format_number(int size, bool is_signed, const uint64_t *abits,
                       const uint64_t *bbits, s_vpi_value *val,
                       text_buf_t *tb);
void vpi_format_real(double value, s_vpi_value *val, text_buf_t *tb);
bool vpi_parse_number(const s_vpi_value *val, int size, uint64_t *abits,
                      uint64_t *bbits);
bool vpi_parse_real(const s_vpi_value *val, double *real);
void vpi_format_strength(uint8_t value, s_vpi_value *val);
bool vpi_is_real(vpiHandle handle);
bool vpi_is_string(vpiHandle handle);
bool vpi_is_formatted(vpiHandle handle);
bool vpi_is_pattern(vpiHandle handle);
rt_scope_t *vpi_calling_scope(void);
rt_scope_t *vpi_context_scope(rt_model_t *m, void *context);
vlog_node_t vpi_scope_body(rt_scope_t *s);
void vpi_scope_timescale(rt_scope_t *s, int64_t *unit, int64_t *precision);
void vpi_format_scope(rt_scope_t *s, text_buf_t *tb);

#endif  // _VPI_PRIV_H
