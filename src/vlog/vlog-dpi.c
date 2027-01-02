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

// Types which can be passed to functions written in C

#include "util.h"
#include "vlog/vlog-dpi.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <string.h>

static const char *get_element_type(vlog_node_t v, dpi_type_t *dt)
{
   // Type of a value which is not an unpacked array

   for (;;) {
      switch (vlog_kind(v)) {
      case V_TYPE_DECL:
      case V_ENUM_DECL:
         v = vlog_type(v);
         break;
      case V_STRUCT_DECL:
      case V_UNION_DECL:
         if (!(vlog_flags(v) & VLOG_F_PACKED))
            return "sorry, unpacked structures are not supported";

         dt->kind  = is_twostate_type(v) ? DPI_BIT_VEC : DPI_LOGIC_VEC;
         dt->width = vlog_size(v);
         return NULL;
      case V_CLASS_DECL:
         return "objects of a class do not have a representation in C";
      case V_VIRTUAL_TYPE:
         return "virtual interfaces do not have a representation in C";
      case V_DATA_TYPE:
         if (!vlog_has_type(v))
            goto known_type;
         else if (vlog_ranges(v) == 0) {
            v = vlog_type(v);
            break;
         }

         dt->kind  = is_twostate_type(v) ? DPI_BIT_VEC : DPI_LOGIC_VEC;
         dt->width = vlog_size(v);
         return NULL;
      default:
         CANNOT_HANDLE(v);
      }
   }

 known_type:
   dt->is_signed = !!(vlog_flags(v) & VLOG_F_SIGNED);
   dt->width     = vlog_size(v);

   const data_type_t kind = vlog_subkind(v);
   switch (kind) {
   case DT_BYTE:      dt->kind = DPI_BYTE; return NULL;
   case DT_SHORTINT:  dt->kind = DPI_SHORTINT; return NULL;
   case DT_INT:       dt->kind = DPI_INT; return NULL;
   case DT_LONGINT:   dt->kind = DPI_LONGINT; return NULL;
   case DT_REAL:
   case DT_REALTIME:  dt->kind = DPI_REAL; return NULL;
   case DT_SHORTREAL: dt->kind = DPI_SHORTREAL; return NULL;
   case DT_STRING:    dt->kind = DPI_STRING; return NULL;
   case DT_CHANDLE:   dt->kind = DPI_CHANDLE; return NULL;
   case DT_INTEGER:
   case DT_TIME:      dt->kind = DPI_LOGIC_VEC; return NULL;
   case DT_BIT:
      dt->kind = vlog_ranges(v) > 0 ? DPI_BIT_VEC : DPI_BIT;
      return NULL;
   case DT_LOGIC:
   case DT_IMPLICIT:
      dt->kind = vlog_ranges(v) > 0 ? DPI_LOGIC_VEC : DPI_LOGIC;
      return NULL;
   case DT_EVENT:
      return "sorry, named events are not supported";
   default:
      return "objects with this type do not have a representation in C";
   }
}

static const char *get_open_type(vlog_node_t v, dpi_type_t *dt)
{
   const vlog_shape_t s = vlog_shape_of(v);
   if (vlog_shape_unpacked(s) > 1)
      return "sorry, open arrays with more than one unpacked dimension are "
         "not supported";
   else if (vlog_subkind(vlog_shape_dim(s, 0)) != V_DIM_UNSIZED)
      return "only an open array declared with [] can have a variable size";

   dt->array = DPI_OPEN;
   return get_element_type(vlog_shape_leaf(s), dt);
}

static const char *get_fixed_type(vlog_node_t type, dpi_type_t *dt)
{
   // The elements only have the dimensions and the number of states

   if (vlog_kind(type) != V_DATA_TYPE)
      return "sorry, arrays with this type are not supported";

   const int nranges = vlog_ranges(type);
   if (vlog_unpacked_dims(type) > 1)
      return "sorry, arrays with more than one unpacked dimension are not "
         "supported";

   dt->array = DPI_FIXED;

   vlog_node_t dim = vlog_range(type, 0);
   const unsigned length = vlog_size(dim);
   if (length > 0 && vlog_subkind(dim) == V_DIM_SIZE)
      dt->right = length - 1;
   else if (length > 0)
      vlog_bounds(dim, &dt->left, &dt->right);

   if (vlog_has_type(type) && nranges == 1)
      return get_element_type(vlog_type(type), dt);

   dt->is_signed = !!(vlog_flags(dim) & VLOG_F_SIGNED);
   dt->width     = length > 0 ? vlog_size(type) / length : 0;

   switch (vlog_subkind(type)) {
   case DT_REAL:
   case DT_REALTIME:
      dt->kind = DPI_REAL;
      return NULL;
   case DT_SHORTREAL:
      dt->kind = DPI_SHORTREAL;
      return NULL;
   case DT_BIT:
      // This may be byte or shortint which have another size
      if (nranges == 2 && (dt->width == 8 || dt->width == 16))
         return "sorry, arrays with fixed size and elements of 8 or 16 bits "
            "are not supported, use an open array declared with []";

      dt->kind = nranges > 1 ? DPI_BIT_VEC : DPI_BIT;
      return NULL;
   case DT_LOGIC:
      dt->kind = nranges > 1 ? DPI_LOGIC_VEC : DPI_LOGIC;
      return NULL;
   default:
      return "sorry, arrays with elements of this type are not supported";
   }
}

const char *vlog_dpi_type(vlog_node_t v, dpi_type_t *dt)
{
   *dt = (dpi_type_t){};

   if (vlog_has_dynamic_dims(v))
      return get_open_type(v, dt);
   else if (vlog_has_unpacked_dims(v) || vlog_unpacked_dims(v) > 0)
      return get_fixed_type(v, dt);
   else
      return get_element_type(v, dt);
}

const char *vlog_dpi_result(vlog_node_t v, dpi_type_t *dt)
{
   // See 1800-2023 section 35.5.5

   if (vlog_has_dynamic_dims(v) || vlog_has_unpacked_dims(v)
       || vlog_unpacked_dims(v) > 0)
      return "a C function cannot return an array";

   const char *error = vlog_dpi_type(v, dt);
   if (error != NULL)
      return error;
   else if (dt->kind == DPI_BIT_VEC || dt->kind == DPI_LOGIC_VEC)
      return "a C function cannot return a vector, integer or time, add an "
         "output argument for it";
   else
      return NULL;
}
