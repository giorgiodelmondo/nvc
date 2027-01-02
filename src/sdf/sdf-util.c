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

#include "util.h"
#include "hash.h"
#include "ident.h"
#include "sdf/sdf-util.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

sdf_file_t *sdf_file_new(int exp_hier_cells, int exp_wild_cells)
{
   sdf_file_t *sdf_file = xcalloc(sizeof(struct _sdf_file));

   sdf_file->hier_map = hash_new(exp_hier_cells);
   sdf_file->name_map = hash_new(exp_wild_cells);

   return sdf_file;
}

void sdf_file_free(sdf_file_t *sdf_file)
{
   for (int i = 0; i < sdf_file->cells.count; i++) {
      sdf_cell_t *cell = sdf_file->cells.items[i];
      ACLEAR(cell->delays);
      ACLEAR(cell->tchecks);
      free(cell);
   }
   ACLEAR(sdf_file->cells);

   hash_free(sdf_file->name_map);
   hash_free(sdf_file->hier_map);

   if (sdf_file->next != NULL)
      sdf_file_free(sdf_file->next);

   free(sdf_file);
}

ident_t sdf_normalise_path(const char *path)
{
   // Instance and port names are compared without regard to case and
   // with the escape characters removed, except before a separator which
   // is a part of the name
   LOCAL_TEXT_BUF tb = tb_new();
   for (const char *p = path; *p != '\0'; p++) {
      if (*p == '\\' && p[1] != '\0') {
         if (*++p == '.')
            tb_append(tb, '\\');
         tb_append(tb, toupper_iso88591(*p));
      }
      else if (*p == '/')
         tb_append(tb, '.');
      else
         tb_append(tb, toupper_iso88591(*p));
   }

   return ident_new(tb_get(tb));
}

const char *sdf_split_path(const char *path, text_buf_t *tb)
{
   // Copies the first name of a hierarchical name without the escape
   // characters and returns the rest or NULL if this is the last one
   tb_rewind(tb);

   for (const char *p = path; *p != '\0'; p++) {
      if (*p == '\\' && p[1] != '\0')
         tb_append(tb, *++p);
      else if (*p == '.')
         return p + 1;
      else
         tb_append(tb, *p);
   }

   return NULL;
}

const char *sdf_parse_spec(const char *arg, sdf_flags_t *spec, ident_t *scope)
{
   // [min=|typ=|max=][INSTANCE=]FILE

   *spec = S_F_TYP_VALUES;
   *scope = NULL;

   if (strncmp(arg, "min=", 4) == 0) {
      *spec = S_F_MIN_VALUES;
      arg += 4;
   }
   else if (strncmp(arg, "typ=", 4) == 0)
      arg += 4;
   else if (strncmp(arg, "max=", 4) == 0) {
      *spec = S_F_MAX_VALUES;
      arg += 4;
   }

   const char *eq = strchr(arg, '=');
   if (eq == NULL)
      return arg;

   // The instance is written with '/' or '.' separators, optionally with a
   // leading separator and the name of the top level
   while (*arg == '/' || *arg == '.')
      arg++;

   if (arg < eq) {
      LOCAL_TEXT_BUF tb = tb_new();
      for (const char *p = arg; p < eq; p++)
         tb_append(tb, *p == '/' ? '.' : *p);

      *scope = ident_new(tb_get(tb));
   }

   return eq + 1;
}

static ident_t sdf_cell_key(ident_t instance)
{
   if (instance == NULL)
      return ident_new(".");
   else
      return sdf_normalise_path(istr(instance));
}

sdf_cell_t *sdf_add_cell(sdf_file_t *sdf, ident_t celltype, ident_t instance)
{
   // Cells for the same instance, or for all instances of the same cell
   // type, are merged
   const bool wild = instance != NULL && icmp(instance, "*");
   hash_t *map = wild ? sdf->name_map : sdf->hier_map;
   ident_t key = wild ? sdf_normalise_path(istr(celltype))
      : sdf_cell_key(instance);

   sdf_cell_t *cell = hash_get(map, key);
   if (cell != NULL) {
      if (cell->celltype == NULL)
         cell->celltype = celltype;
      return cell;
   }

   cell = xcalloc(sizeof(sdf_cell_t));
   cell->celltype = celltype;
   cell->instance = instance;

   hash_put(map, key, cell);
   APUSH(sdf->cells, cell);

   return cell;
}

sdf_cell_t *sdf_find_cell(sdf_file_t *sdf, ident_t path)
{
   return hash_get(sdf->hier_map, sdf_cell_key(path));
}

sdf_cell_t *sdf_find_celltype(sdf_file_t *sdf, ident_t celltype)
{
   return hash_get(sdf->name_map, sdf_normalise_path(istr(celltype)));
}
