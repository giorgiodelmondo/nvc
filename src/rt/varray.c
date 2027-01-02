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
#include "array.h"
#include "jit/jit.h"
#include "jit/jit-exits.h"
#include "rt/random.h"
#include "rt/varray.h"
#include "rt/vstring.h"
#include "thread.h"

#include <assert.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#define MIN_CAPACITY 8

typedef struct {
   const varray_t *keys;
   int64_t         flags;
   bool            reverse;
} order_t;

typedef struct {
   const uint64_t *words;
   unsigned        size;        // Number of bits in each scalar
   bool            fourstate;
} format_src_t;

static __thread order_t order;

static __thread wide_key_t *scratch_key;
static __thread size_t      scratch_size;

static const uint64_t zero_word = 0;

static A(int64_t *)  tables;
static nvc_lock_t    lock;

static varray_t *clone_array(const varray_t *a);

static inline varray_t *get_array(int64_t handle)
{
   return (varray_t *)(intptr_t)handle;
}

static inline int64_t get_handle(const varray_t *a)
{
   return (intptr_t)a;
}

static inline size_t scalar_bytes(const varray_t *a)
{
   return (a->layout & ARRAY_FOUR_STATE) ? 16 : 8;
}

static inline size_t elem_bytes(const varray_t *a)
{
   return ARRAY_SCALARS(a->layout) * scalar_bytes(a);
}

static inline char *elem_ptr(const varray_t *a, int64_t nth)
{
   return a->data + nth * elem_bytes(a);
}

static const int64_t *intern_table(const int64_t *table)
{
   // The constants of a function may be freed before the array

   const size_t bytes = (table[1] + 2) * sizeof(int64_t);

   SCOPED_LOCK(lock);

   for (int i = 0; i < tables.count; i++) {
      if (memcmp(tables.items[i], table, 2 * sizeof(int64_t)) == 0
          && memcmp(tables.items[i], table, bytes) == 0)
         return tables.items[i];
   }

   int64_t *copy = xmalloc(bytes);
   memcpy(copy, table, bytes);
   APUSH(tables, copy);
   return copy;
}

static void set_count(varray_t *a, int64_t count)
{
   a->count = count;
   a->limit = a->shared || a->watch != NULL ? 0 : count;
}

static varray_t *alloc_array(int64_t layout, const int64_t *table,
                             int64_t count, int64_t capacity)
{
   varray_t *a = jit_mspace_alloc(sizeof(varray_t));
   memset(a, '\0', sizeof(varray_t));

   a->layout = layout;
   a->table  = table;

   const size_t bytes = elem_bytes(a);
   if (capacity > INT32_MAX || capacity > SIZE_MAX / 2 / bytes)
      jit_msg(NULL, DIAG_FATAL, "dynamic array with %"PRIi64" elements is too "
              "large", capacity);

   if (capacity > 0) {
      a->size = capacity * bytes;
      a->base = a->data = jit_mspace_alloc(a->size);
      memset(a->base, '\0', a->size);
   }

   set_count(a, count);
   return a;
}

static void notify_change(varray_t *a)
{
   if (a->watch != NULL)
      x_trigger_event(a->watch, 0, -1);
}

static int64_t share_handle(int64_t handle)
{
   // The same object is used by two variables until one is changed

   varray_t *a = get_array(handle);
   if (a == NULL || a->shared)
      return handle;
   else if (a->pins > 0 || a->watch != NULL)
      return get_handle(clone_array(a));

   a->shared = true;
   a->limit  = 0;
   return handle;
}

static uint64_t *share_words(uint64_t *words, const int64_t *table)
{
   // Arrays which are members of a structure

   uint64_t *copy = words;
   const int64_t nwords = table[0], npos = table[1];
   for (int64_t i = 0; i < npos; i++) {
      const int64_t pos = table[2 + i];
      const int64_t handle = share_handle(words[pos]);
      if (handle == words[pos])
         continue;

      if (copy == words) {
         copy = jit_mspace_alloc(nwords * sizeof(uint64_t));
         memcpy(copy, words, nwords * sizeof(uint64_t));
      }

      copy[pos] = handle;
   }

   return copy;
}

static void share_copy(const varray_t *a, char *p, int64_t count)
{
   // The elements at this address were copied from another array

   if (!(a->layout & (ARRAY_HANDLES | ARRAY_EMBEDDED)))
      return;

   const size_t stride = scalar_bytes(a);
   const int64_t nscalars = count * ARRAY_SCALARS(a->layout);

   for (int64_t i = 0; i < nscalars; i++, p += stride) {
      if (a->layout & ARRAY_HANDLES)
         *(int64_t *)p = share_handle(*(int64_t *)p);
      else
         *(uint64_t **)p = share_words(*(uint64_t **)p, a->table);
   }
}

static void share_elems(varray_t *a, int64_t first, int64_t count)
{
   share_copy(a, elem_ptr(a, first), count);
}

static varray_t *clone_part(const varray_t *a, int64_t first, int64_t count)
{
   varray_t *new = alloc_array(a->layout, a->table, count, count);
   if (count > 0) {
      memcpy(new->data, elem_ptr(a, first), count * elem_bytes(a));
      share_elems(new, 0, count);
   }

   return new;
}

static vassoc_t *new_map(const varray_t *a, int64_t key)
{
   // All keys which do not fit in a word are compared in the same way

   array_key_t kind = ASSOC_KEY_KIND(key);
   if (kind == ARRAY_KEY_WILDCARD || ASSOC_KEY_WIDTH(key) > 64)
      kind = ARRAY_KEY_WIDE;

   return vassoc_new(kind, elem_bytes(a));
}

static varray_t *alloc_assoc(int64_t key, int64_t layout, const int64_t *table)
{
   varray_t *a = alloc_array(layout, table, 0, 0);

   a->assoc = jit_mspace_alloc(sizeof(assoc_t));
   memset(a->assoc, '\0', sizeof(assoc_t));

   a->assoc->key = key;
   a->assoc->map = new_map(a, key);
   return a;
}

static varray_t *clone_assoc(const varray_t *a, bool empty)
{
   varray_t *new = alloc_assoc(a->assoc->key, a->layout, a->table);
   new->assoc->init = a->assoc->init;
   new->assoc->def  = a->assoc->def;

   if (empty)
      return new;

   uint64_t key;
   char *from;
   for (assoc_iter_t it = {}; vassoc_next(a->assoc->map, &it, &key, &from);) {
      char *to = vassoc_insert(new->assoc->map, key);
      memcpy(to, from, elem_bytes(a));
      share_copy(new, to, 1);
   }

   new->count = a->count;
   return new;
}

static varray_t *clone_array(const varray_t *a)
{
   if (a->assoc != NULL)
      return clone_assoc(a, false);

   return clone_part(a, 0, a->count);
}

static varray_t *own_array(varray_t *a)
{
   // Called before any change

   return a->shared ? clone_array(a) : a;
}

varray_t *varray_own(varray_t *a)
{
   return own_array(a);
}

static void check_pins(const varray_t *a)
{
   if (a->pins > 0)
      jit_msg(NULL, DIAG_FATAL, "sorry, elements cannot be inserted in or "
              "removed from an array while one of them is passed by "
              "reference");
}

static void make_space(varray_t *a, int64_t front, int64_t back)
{
   // Make sure there is space for some more elements at one of the ends.
   // The time for each is constant on average.

   const size_t bytes = elem_bytes(a);
   const int64_t capacity = a->size / bytes;
   const int64_t have_front = (a->data - a->base) / bytes;
   const int64_t have_back = capacity - have_front - a->count;

   if (have_front >= front && have_back >= back)
      return;

   check_pins(a);

   const size_t used = a->count * bytes;

   if (have_front + have_back > a->count + front + back) {
      // More than half of the buffer is free
      const int64_t spare = have_front + have_back - front - back;
      const int64_t gap = front > 0 ? front + spare / 2 : 0;
      char *data = a->base + gap * bytes;
      memmove(data, a->data, used);

      if (data > a->base)
         memset(a->base, '\0', data - a->base);
      if (data + used < a->base + a->size)
         memset(data + used, '\0', a->base + a->size - data - used);

      a->data = data;
      return;
   }

   int64_t new_capacity = a->count + front + back;
   new_capacity = MAX(MIN_CAPACITY, new_capacity + new_capacity / 2);

   const int64_t spare = new_capacity - a->count - front - back;
   const int64_t gap = front > 0 ? front + spare / 2 : 0;

   varray_t *new = alloc_array(a->layout, a->table, 0, new_capacity);
   char *data = new->base + gap * bytes;
   if (used > 0)
      memcpy(data, a->data, used);

   a->base = new->base;
   a->size = new->size;
   a->data = data;
}

static void clear_elems(varray_t *a, int64_t first, int64_t count)
{
   // Do not keep objects referenced by a removed element
   memset(elem_ptr(a, first), '\0', count * elem_bytes(a));
}

static char *insert_elems(varray_t *a, int64_t pos, int64_t count)
{
   // Returns a pointer to the space for the new elements

   const size_t bytes = elem_bytes(a);

   if (pos != a->count)
      check_pins(a);

   if (pos == 0 && a->count > 0) {
      make_space(a, count, 0);
      a->data -= count * bytes;
   }
   else {
      make_space(a, 0, count);

      if (pos < a->count)
         memmove(elem_ptr(a, pos + count), elem_ptr(a, pos),
                 (a->count - pos) * bytes);
   }

   set_count(a, a->count + count);
   return elem_ptr(a, pos);
}

static void remove_elems(varray_t *a, int64_t pos, int64_t count)
{
   const size_t bytes = elem_bytes(a);

   check_pins(a);

   if (pos == 0) {
      clear_elems(a, 0, count);
      a->data += count * bytes;
   }
   else {
      if (pos + count < a->count)
         memmove(elem_ptr(a, pos), elem_ptr(a, pos + count),
                 (a->count - pos - count) * bytes);

      clear_elems(a, a->count - count, count);
   }

   set_count(a, a->count - count);

   if (a->count == 0)
      a->data = a->base;
}

static void index_warning(const varray_t *a, int64_t index, const char *what)
{
   const int64_t count = a == NULL ? 0 : a->count;

   if (index == ARRAY_UNKNOWN)
      jit_msg(NULL, DIAG_WARN, "%s ignored as the index is unknown", what);
   else
      jit_msg(NULL, DIAG_WARN, "%s ignored as index %"PRIi64" is outside "
              "the bounds of an array with %"PRIi64" element%s", what, index,
              count, count == 1 ? "" : "s");
}

static uint64_t *key_words(const varray_t *a, int32_t nth, int plane,
                           unsigned width)
{
   uint64_t *slot = (uint64_t *)elem_ptr(a, nth) + plane;
   return width > 64 ? *(uint64_t **)slot : slot;
}

static int compare_keys(const varray_t *keys, int64_t flags, int32_t left,
                        int32_t right)
{
   switch (ARRAY_KEY_KIND(flags)) {
   case ARRAY_KEY_REAL:
      {
         const double l = *(double *)elem_ptr(keys, left);
         const double r = *(double *)elem_ptr(keys, right);
         return l < r ? -1 : l > r;
      }
   case ARRAY_KEY_STRING:
      {
         size_t llen, rlen;
         const char *l = vstring_get(*(int64_t *)elem_ptr(keys, left), &llen);
         const char *r = vstring_get(*(int64_t *)elem_ptr(keys, right), &rlen);
         const int cmp = memcmp(l, r, MIN(llen, rlen));
         return cmp ?: (llen < rlen ? -1 : llen > rlen);
      }
   default:
      break;
   }

   const unsigned width = ARRAY_KEY_WIDTH(flags);
   const bool is_signed = ARRAY_KEY_KIND(flags) == ARRAY_KEY_SIGNED;

   // The planes with the unknown bits are only used if the others are equal
   const int nplanes = (keys->layout & ARRAY_FOUR_STATE) ? 2 : 1;
   for (int plane = 0; plane < nplanes; plane++) {
      const uint64_t *l = key_words(keys, left, plane, width);
      const uint64_t *r = key_words(keys, right, plane, width);

      for (int i = (width - 1) / 64; i >= 0; i--) {
         uint64_t lword = l[i], rword = r[i];

         if (i == (width - 1) / 64 && width % 64 != 0) {
            const uint64_t mask = (UINT64_C(1) << (width % 64)) - 1;
            lword &= mask;
            rword &= mask;
         }

         if (is_signed && plane == 0 && i == (width - 1) / 64) {
            const uint64_t sign = UINT64_C(1) << ((width - 1) % 64);
            lword ^= sign;
            rword ^= sign;
         }

         if (lword != rword)
            return lword < rword ? -1 : 1;
      }
   }

   return 0;
}

static int compare_order(const void *a, const void *b)
{
   const int32_t left = *(const int32_t *)a, right = *(const int32_t *)b;
   const int cmp = compare_keys(order.keys, order.flags, left, right);
   if (cmp != 0)
      return order.reverse ? -cmp : cmp;
   else
      return left < right ? -1 : 1;   // Equal elements stay in order
}

static varray_t *order_array(const varray_t *keys, int64_t flags)
{
   // Returns an array with the positions of some elements

   const int64_t count = keys == NULL ? 0 : keys->count;
   if (count == 0)
      return NULL;

   int32_t *list LOCAL = xmalloc_array(count, sizeof(int32_t));
   for (int64_t i = 0; i < count; i++)
      list[i] = i;

   int64_t nresults = count;

   const array_order_t kind = ARRAY_KEY_ORDER(flags);
   switch (kind) {
   case ARRAY_REVERSE:
      for (int64_t i = 0; i < count; i++)
         list[i] = count - 1 - i;
      break;
   case ARRAY_SHUFFLE:
      for (int64_t i = count - 1; i > 0; i--) {
         const int64_t j = (get_random() * (uint64_t)(i + 1)) >> 32;
         const int32_t tmp = list[i];
         list[i] = list[j];
         list[j] = tmp;
      }
      break;
   case ARRAY_MIN:
   case ARRAY_MAX:
      {
         int64_t best = 0;
         for (int64_t i = 1; i < count; i++) {
            const int cmp = compare_keys(keys, flags, i, best);
            if (kind == ARRAY_MIN ? cmp < 0 : cmp > 0)
               best = i;
         }

         list[0] = best;
         nresults = 1;
      }
      break;
   case ARRAY_SORT:
   case ARRAY_RSORT:
   case ARRAY_UNIQUE:
      {
         order.keys    = keys;
         order.flags   = flags;
         order.reverse = kind == ARRAY_RSORT;

         qsort(list, count, sizeof(int32_t), compare_order);

         order.keys = NULL;

         if (kind != ARRAY_UNIQUE)
            break;

         // Only the first of the elements with the same value
         bool *first LOCAL = xcalloc_array(count, sizeof(bool));
         for (int64_t i = 0; i < count; i++) {
            if (i == 0
                || compare_keys(keys, flags, list[i - 1], list[i]) != 0)
               first[list[i]] = true;
         }

         nresults = 0;
         for (int64_t i = 0; i < count; i++) {
            if (first[i])
               list[nresults++] = i;
         }
      }
      break;
   }

   varray_t *result =
      alloc_array(ARRAY_LAYOUT(1, 0), NULL, nresults, nresults);
   for (int64_t i = 0; i < nresults; i++)
      *(int64_t *)elem_ptr(result, i) = list[i];

   return result;
}

static varray_t *pick_elems(const varray_t *a, const varray_t *list)
{
   if (list == NULL || a == NULL)
      return NULL;

   varray_t *new = alloc_array(a->layout, a->table, list->count, list->count);

   const size_t bytes = elem_bytes(a);
   for (int64_t i = 0; i < list->count; i++) {
      const int64_t nth = *(int64_t *)elem_ptr(list, i);
      memcpy(elem_ptr(new, i), elem_ptr(a, nth), bytes);
   }

   share_elems(new, 0, new->count);
   return new;
}

static uint64_t read_bits(const format_src_t *src, int plane, unsigned pos,
                          unsigned count)
{
   // Up to 64 bits starting from a position counted from the left

   if (plane > 0 && !src->fourstate)
      return 0;

   uint64_t result = 0;
   for (unsigned i = pos; i < pos + count; i++) {
      const uint64_t *word = src->words
         + (i / src->size) * (src->fourstate ? 2 : 1) + plane;

      const unsigned bit = src->size - 1 - i % src->size;
      if (src->size > 64) {
         word = (const uint64_t *)(uintptr_t)*word;
         word = word == NULL ? &zero_word : word + bit / 64;
      }

      result = (result << 1) | ((*word >> (bit % 64)) & 1);
   }

   return result;
}

static void format_binary(text_buf_t *tb, const format_src_t *src,
                          unsigned pos, unsigned size)
{
   for (unsigned i = 0; i < size; i++) {
      const int abit = read_bits(src, 0, pos + i, 1);
      const int bbit = read_bits(src, 1, pos + i, 1);
      tb_append(tb, "01zx"[(bbit << 1) | abit]);
   }
}

static void format_integer(text_buf_t *tb, const format_src_t *src,
                           unsigned pos, unsigned size, bool is_signed)
{
   for (unsigned i = 0; i < size; i += 64) {
      if (read_bits(src, 1, pos + i, MIN(64, size - i)) != 0) {
         tb_printf(tb, "%u'b", size);
         format_binary(tb, src, pos, size);
         return;
      }
   }

   const bool negative = is_signed && read_bits(src, 0, pos, 1);

   if (size <= 64) {
      uint64_t value = read_bits(src, 0, pos, size);
      if (negative) {
         if (size < 64)
            value |= UINT64_MAX << size;
         tb_printf(tb, "%"PRIi64, (int64_t)value);
      }
      else
         tb_printf(tb, "%"PRIu64, value);

      return;
   }

   // Convert the absolute value starting from the last digits

   const unsigned nwords = (size + 31) / 32;
   uint32_t *words LOCAL = xmalloc_array(nwords, sizeof(uint32_t));
   uint64_t carry = negative;
   for (unsigned i = 0; i < nwords; i++) {
      const unsigned count = MIN(32, size - i * 32);
      uint32_t word = read_bits(src, 0, pos + size - i * 32 - count, count);
      if (negative) {
         word = ~word;
         if (count < 32)
            word &= (UINT32_C(1) << count) - 1;
      }

      carry += word;
      words[i] = carry;
      carry >>= 32;
   }

   const unsigned maxdigits = size / 3 + 2;
   char *digits LOCAL = xmalloc(maxdigits + 1);
   char *p = digits + maxdigits;
   *p = '\0';

   bool more;
   do {
      uint64_t rem = 0;
      more = false;
      for (int i = nwords - 1; i >= 0; i--) {
         const uint64_t part = (rem << 32) | words[i];
         words[i] = part / 10;
         rem = part % 10;
         more |= words[i] != 0;
      }

      *--p = '0' + rem;
   } while (more);

   if (negative)
      tb_append(tb, '-');
   tb_cat(tb, p);
}

static const char *format_assoc(text_buf_t *tb, const char *desc,
                                const format_src_t *src, unsigned pos);

static const char *format_value(text_buf_t *tb, const char *desc,
                                const format_src_t *src, unsigned pos)
{
   // Write the value with the type in the description or only find the end
   // of the description if there is no value.  See vlog_describe_type for
   // the format of the description.

   const char kind = *desc++;

   switch (kind) {
   case 'i':
   case 'u':
      {
         const unsigned size = strtoul(desc, (char **)&desc, 10);
         if (src != NULL)
            format_integer(tb, src, pos, size, kind == 'i');
      }
      return desc + 1;

   case 'h':
      if (src != NULL) {
         const uint64_t ptr = read_bits(src, 0, pos, 64);
         if (ptr == 0)
            tb_cat(tb, "null");
         else
            tb_printf(tb, "0x%"PRIx64, ptr);
      }
      return desc;

   case 'o':
      {
         // Name of the class of an object
         const char *end = strchr(desc, ',');
         if (src == NULL)
            ;
         else if (read_bits(src, 0, pos, 64) == 0)
            tb_cat(tb, "null");
         else
            tb_catn(tb, desc, end - desc);

         return end + 1;
      }

   case 'r':
      if (src != NULL) {
         const jit_scalar_t value = { .integer = read_bits(src, 0, pos, 64) };
         tb_printf(tb, "%g", value.real);
      }
      return desc;

   case 's':
      if (src != NULL) {
         size_t len;
         const char *str = vstring_get(read_bits(src, 0, pos, 32), &len);
         tb_append(tb, '"');
         tb_catn(tb, str, len);
         tb_append(tb, '"');
      }
      return desc;

   case 'e':
      {
         // Size, value and name of each literal, and the base type
         const unsigned size = strtoul(desc, (char **)&desc, 10);
         desc++;

         LOCAL_TEXT_BUF bits = tb_new();
         if (src != NULL)
            format_binary(bits, src, pos, size);

         bool found = src == NULL;
         while (*desc != ';') {
            const char *name = desc + size, *end = strchr(name, ',');
            if (!found && strncmp(desc, tb_get(bits), size) == 0) {
               tb_catn(tb, name, end - name);
               found = true;
            }

            desc = end + 1;
         }

         return format_value(tb, desc + 1, found ? NULL : src, pos);
      }

   case '{':
      {
         // Offset, name and type of each member
         if (src != NULL)
            tb_cat(tb, "'{");

         for (int i = 0; *desc != '}'; i++) {
            const unsigned offset = strtoul(desc, (char **)&desc, 10);
            const char *name = desc + 1, *end = strchr(name, ',');

            if (src != NULL) {
               if (i > 0)
                  tb_append(tb, ',');
               tb_catn(tb, name, end - name);
               tb_append(tb, ':');
            }

            desc = format_value(tb, end + 1, src, pos + offset);
         }

         if (src != NULL)
            tb_append(tb, '}');
      }
      return desc + 1;

   case '[':
      {
         // Number of elements, size of an element and type
         const unsigned count = strtoul(desc, (char **)&desc, 10);
         const unsigned size = strtoul(desc + 1, (char **)&desc, 10);
         const char *elem = desc + 1;

         desc = format_value(tb, elem, NULL, 0);

         if (src != NULL) {
            tb_cat(tb, "'{");
            for (unsigned i = 0; i < count; i++) {
               if (i > 0)
                  tb_append(tb, ',');
               format_value(tb, elem, src, pos + i * size);
            }
            tb_append(tb, '}');
         }
      }
      return desc;

   case 'q':
      {
         // Size of a scalar and type of the elements
         const unsigned size = strtoul(desc, (char **)&desc, 10);
         const char *elem = desc + 1;

         desc = format_value(tb, elem, NULL, 0);

         if (src != NULL) {
            const varray_t *a = get_array(read_bits(src, 0, pos, 64));
            const int64_t count = a == NULL ? 0 : a->count;

            tb_cat(tb, "'{");
            for (int64_t i = 0; i < count; i++) {
               if (i > 0)
                  tb_append(tb, ',');

               const format_src_t sub = {
                  .words     = (const uint64_t *)elem_ptr(a, i),
                  .size      = size,
                  .fourstate = a->layout & ARRAY_FOUR_STATE,
               };
               format_value(tb, elem, &sub, 0);
            }
            tb_append(tb, '}');
         }
      }
      return desc;

   case 'a':
      return format_assoc(tb, desc, src, pos);

   default:
      should_not_reach_here();
   }
}

static inline uint64_t top_mask(unsigned width)
{
   return width % 64 == 0 ? UINT64_MAX : (UINT64_C(1) << (width % 64)) - 1;
}

static bool decode_key(int64_t flags, jit_scalar_t arg, uint64_t *key)
{
   // Convert an index to the form which is used in the map.  A key with
   // more than one word is only valid until the next call.

   const array_key_t kind = ASSOC_KEY_KIND(flags);
   const unsigned width = ASSOC_KEY_WIDTH(flags);

   if (flags & ASSOC_UNKNOWN)
      return false;

   if (kind == ARRAY_KEY_STRING) {
      *key = (vstring_t)arg.integer;
      return true;
   }
   else if (kind != ARRAY_KEY_WILDCARD && width <= 64) {
      *key = arg.integer;
      if (kind == ARRAY_KEY_SIGNED)
         *key ^= UINT64_C(1) << 63;
      return true;
   }

   const uint64_t *words = (const uint64_t *)&arg.integer;
   const size_t nwords = (width + 63) / 64;

   if (flags & ASSOC_POINTER) {
      const uint64_t *const *planes = arg.pointer;
      words = planes[0];

      for (size_t i = 0; planes[1] != NULL && i < nwords; i++) {
         const uint64_t mask = i + 1 == nwords ? top_mask(width) : UINT64_MAX;
         if (planes[1][i] & mask)
            return false;
      }
   }

   if (nwords > scratch_size) {
      scratch_key = xrealloc(scratch_key, sizeof(wide_key_t)
                             + nwords * sizeof(uint64_t));
      scratch_size = nwords;
   }

   wide_key_t *wk = scratch_key;
   memcpy(wk->words, words, nwords * sizeof(uint64_t));
   wk->nwords = nwords;

   wk->words[nwords - 1] &= top_mask(width);

   if (kind == ARRAY_KEY_SIGNED)
      wk->words[nwords - 1] ^= UINT64_C(1) << ((width - 1) % 64);
   else if (kind == ARRAY_KEY_WILDCARD) {
      // Zeros on the left are ignored
      while (wk->nwords > 0 && wk->words[wk->nwords - 1] == 0)
         wk->nwords--;
   }

   *key = (uintptr_t)wk;
   return true;
}

static uint64_t save_key(uint64_t key)
{
   if (key != (uintptr_t)scratch_key || key == 0)
      return key;

   const size_t bytes =
      sizeof(wide_key_t) + scratch_key->nwords * sizeof(uint64_t);
   wide_key_t *copy = jit_mspace_alloc(bytes);
   memcpy(copy, scratch_key, bytes);
   return (uintptr_t)copy;
}

static size_t wide_key_words(int64_t type, uint64_t key)
{
   // Size of one plane of the vector for a key or zero if it is one word

   const array_key_t kind = ASSOC_KEY_KIND(type);
   if (kind == ARRAY_KEY_STRING)
      return 0;
   else if (kind != ARRAY_KEY_WILDCARD && ASSOC_KEY_WIDTH(type) <= 64)
      return 0;

   return MAX(1, ((const wide_key_t *)(uintptr_t)key)->nwords);
}

static void encode_key(int64_t type, uint64_t key, uint64_t *out,
                       uint64_t *planes)
{
   // Reverse of decode_key.  The result has one word or for a wide key the
   // addresses of the two planes of a vector which are stored in PLANES.

   const array_key_t kind = ASSOC_KEY_KIND(type);
   const unsigned width = ASSOC_KEY_WIDTH(type);

   if (kind == ARRAY_KEY_STRING)
      out[0] = key;
   else if (kind != ARRAY_KEY_WILDCARD && width <= 64) {
      if (kind == ARRAY_KEY_SIGNED)
         key ^= UINT64_C(1) << 63;

      out[0] = key & top_mask(width);
   }
   else {
      const wide_key_t *wk = (const wide_key_t *)(uintptr_t)key;
      const size_t nwords = wide_key_words(type, key);
      memset(planes, '\0', nwords * 2 * sizeof(uint64_t));
      memcpy(planes, wk->words, wk->nwords * sizeof(uint64_t));

      if (kind == ARRAY_KEY_SIGNED)
         planes[nwords - 1] ^= UINT64_C(1) << ((width - 1) % 64);

      out[0] = (uintptr_t)planes;
      out[1] = (uintptr_t)(planes + nwords);
   }
}

static void load_key(int64_t type, uint64_t key, uint64_t *out)
{
   // The planes of a wide key are in the garbage collected heap

   const size_t nwords = wide_key_words(type, key);
   uint64_t *planes = NULL;
   if (nwords > 0)
      planes = jit_mspace_alloc(nwords * 2 * sizeof(uint64_t));

   encode_key(type, key, out, planes);
}

static uint64_t *alloc_planes(int64_t type, uint64_t key)
{
   // Used for printing which may be outside of the simulation
   return xmalloc_array(wide_key_words(type, key) * 2 + 1, sizeof(uint64_t));
}

static format_src_t key_source(int64_t type, uint64_t key, uint64_t *out,
                               uint64_t *planes)
{
   encode_key(type, key, out, planes);

   unsigned width = ASSOC_KEY_WIDTH(type);
   switch (ASSOC_KEY_KIND(type)) {
   case ARRAY_KEY_STRING:
      width = 32;
      break;
   case ARRAY_KEY_WILDCARD:
      {
         const wide_key_t *wk = (const wide_key_t *)(uintptr_t)key;
         width = MAX(1, wk->nwords) * 64;
         if (width == 64)
            out[0] = *(const uint64_t *)(uintptr_t)out[0];
      }
      break;
   }

   const format_src_t src = { .words = out, .size = width };
   return src;
}

static void format_key(text_buf_t *tb, int64_t type, uint64_t key)
{
   uint64_t out[2], *planes LOCAL = alloc_planes(type, key);
   const format_src_t src = key_source(type, key, out, planes);

   if (ASSOC_KEY_KIND(type) == ARRAY_KEY_STRING)
      format_value(tb, "s", &src, 0);
   else
      format_integer(tb, &src, 0, src.size,
                     ASSOC_KEY_KIND(type) == ARRAY_KEY_SIGNED);
}

void varray_format_key(const varray_t *a, uint64_t key, text_buf_t *tb)
{
   format_key(tb, a->assoc->key, key);
}

static const char *format_assoc(text_buf_t *tb, const char *desc,
                                const format_src_t *src, unsigned pos)
{
   // Size of a scalar and types of the keys and elements

   const unsigned size = strtoul(desc, (char **)&desc, 10);
   const char *kdesc = desc + 1, *elem = kdesc + 1;
   if (*kdesc != '*')
      elem = format_value(tb, kdesc, NULL, 0);

   desc = format_value(tb, elem, NULL, 0);

   if (src == NULL)
      return desc;

   const varray_t *a = get_array(read_bits(src, 0, pos, 64));

   tb_cat(tb, "'{");

   if (a != NULL) {
      uint64_t key;
      char *ptr;
      const int64_t type = a->assoc->key;
      bool first = true;
      for (assoc_iter_t it = {}; vassoc_next(a->assoc->map, &it, &key, &ptr);
           first = false) {
         if (!first)
            tb_append(tb, ',');

         if (*kdesc == '*')
            format_key(tb, type, key);
         else {
            uint64_t out[2], *planes LOCAL = alloc_planes(type, key);
            const format_src_t ksrc = key_source(type, key, out, planes);
            format_value(tb, kdesc, &ksrc, 0);
         }

         tb_append(tb, ':');

         const format_src_t sub = {
            .words     = (const uint64_t *)ptr,
            .size      = size,
            .fourstate = a->layout & ARRAY_FOUR_STATE,
         };
         format_value(tb, elem, &sub, 0);
      }
   }

   tb_append(tb, '}');
   return desc;
}

static void key_warning(int64_t flags, const uint64_t *key, const char *what)
{
   if (key == NULL)
      jit_msg(NULL, DIAG_WARN, "%s ignored as the index of the associative "
              "array is unknown", what);
   else {
      LOCAL_TEXT_BUF tb = tb_new();
      format_key(tb, flags, *key);
      jit_msg(NULL, DIAG_WARN, "%s an associative array which has no element "
              "with index %s", what, tb_get(tb));
   }
}

static varray_t *assoc_keys(const varray_t *a, int64_t layout)
{
   if (a == NULL || a->count == 0)
      return NULL;

   varray_t *new = alloc_array(layout, NULL, a->count, a->count);

   uint64_t key;
   char *ptr, *p = new->data;
   for (assoc_iter_t it = {}; vassoc_next(a->assoc->map, &it, &key, &ptr);
        p += elem_bytes(new)) {
      uint64_t out[2] = {};
      load_key(a->assoc->key, key, out);
      memcpy(p, out, elem_bytes(new));
   }

   return new;
}

static varray_t *assoc_values(const varray_t *a)
{
   if (a == NULL || a->count == 0)
      return NULL;

   varray_t *new = alloc_array(a->layout, a->table, a->count, a->count);

   uint64_t key;
   char *ptr, *p = new->data;
   for (assoc_iter_t it = {}; vassoc_next(a->assoc->map, &it, &key, &ptr);
        p += elem_bytes(a))
      memcpy(p, ptr, elem_bytes(a));

   share_elems(new, 0, a->count);
   return new;
}

static bool assoc_same_keys(const varray_t *a, const varray_t *b)
{
   const int64_t acount = a == NULL ? 0 : a->count;
   const int64_t bcount = b == NULL ? 0 : b->count;

   if (acount != bcount)
      return false;
   else if (acount == 0 || a == b)
      return true;

   uint64_t akey, bkey;
   char *aptr, *bptr;
   for (assoc_iter_t ai = {}, bi = {};
        vassoc_next(a->assoc->map, &ai, &akey, &aptr)
           && vassoc_next(b->assoc->map, &bi, &bkey, &bptr);) {
      if (!vassoc_same_key(a->assoc->map, akey, bkey))
         return false;
   }

   return true;
}

static char *insert_entry(varray_t *a, uint64_t key)
{
   char *ptr = vassoc_insert(a->assoc->map, save_key(key));
   a->count++;

   const char *init = a->assoc->def ?: a->assoc->init;
   if (init != NULL) {
      memcpy(ptr, init, elem_bytes(a));
      share_copy(a, ptr, 1);
   }

   return ptr;
}

static void assoc_op(array_op_t op, jit_scalar_t *args)
{
   // Operations on associative arrays, see 1800-2023 sections 7.8 and 7.9

   const int64_t flags = args[3].integer;

   varray_t *a = get_array(args[1].integer);
   int64_t result = args[1].integer;
   uint64_t key;

   switch (op) {
   case ASSOC_NEW:
      {
         // Type of the keys, layout and table
         const int64_t layout = args[2].integer;
         const int64_t *table = NULL;
         if (layout & ARRAY_EMBEDDED)
            table = intern_table(args[3].pointer);

         result = get_handle(alloc_assoc(args[1].integer, layout, table));
      }
      break;

   case ASSOC_DEFAULT:
      {
         // Pointer to the value and true for one in an assignment pattern
         char *copy = jit_mspace_alloc(elem_bytes(a));
         memcpy(copy, args[2].pointer, elem_bytes(a));
         share_copy(a, copy, 1);

         if (flags)
            a->assoc->def = copy;
         else
            a->assoc->init = copy;
      }
      break;

   case ASSOC_FIND:
      {
         const bool valid = decode_key(flags, args[2], &key);
         const char *ptr = NULL;
         if (valid && a != NULL)
            ptr = vassoc_find(a->assoc->map, key);

         if (!valid)
            key_warning(flags, NULL, "read");
         else if (ptr == NULL && a != NULL && a->assoc->def != NULL)
            ptr = a->assoc->def;
         else if (ptr == NULL && !(flags & ASSOC_QUIET))
            key_warning(flags, &key, "read of");

         result = (intptr_t)ptr;
      }
      break;

   case ASSOC_OWN:
      {
         char *ptr = NULL;
         if (!decode_key(flags, args[2], &key))
            key_warning(flags, NULL, "assignment");
         else {
            ptr = vassoc_find(a->assoc->map, key);

            if (ptr != NULL || !(flags & ASSOC_NO_ALLOC)) {
               varray_t *own = own_array(a);
               if (ptr == NULL)
                  ptr = insert_entry(own, key);
               else if (own != a)
                  ptr = vassoc_find(own->assoc->map, key);

               a = own;
               notify_change(a);
            }
         }

         a->assoc->owned = ptr;
         result = get_handle(a);
      }
      break;

   case ASSOC_OWNED:
      result = (intptr_t)a->assoc->owned;
      a->assoc->owned = NULL;
      break;

   case ASSOC_EXISTS:
      if (!decode_key(flags, args[2], &key)) {
         key_warning(flags, NULL, "method exists");
         result = 0;
      }
      else
         result = a != NULL && vassoc_find(a->assoc->map, key) != NULL;
      break;

   case ASSOC_REMOVE:
      if (!decode_key(flags, args[2], &key))
         key_warning(flags, NULL, "method delete");
      else if (a != NULL && vassoc_find(a->assoc->map, key) != NULL) {
         // There may be a reference to the removed element
         a = own_array(a);
         vassoc_remove(a->assoc->map, key, a->pins == 0);
         a->count--;
         notify_change(a);
         result = get_handle(a);
      }
      break;

   case ASSOC_CLEAR:
      // The default value in an assignment pattern is not removed
      if (a == NULL || a->count == 0)
         break;
      else if (a->watch != NULL) {
         a->assoc->map = new_map(a, a->assoc->key);
         a->count = 0;
         notify_change(a);
      }
      else
         result = get_handle(clone_assoc(a, true));
      break;

   case ASSOC_STEP:
      {
         // Pointer to the key which is replaced, returns false if there is
         // no other
         const assoc_dir_t dir = ASSOC_KEY_DIR(flags);
         uint64_t *ptr = args[2].pointer;
         const bool use_key = dir == ASSOC_NEXT_KEY || dir == ASSOC_PREV_KEY;

         result = 0;

         if (use_key) {
            jit_scalar_t arg = { .pointer = ptr };
            if (!(flags & ASSOC_POINTER))
               arg.integer = *ptr;

            if (!decode_key(flags, arg, &key)) {
               key_warning(flags, NULL,
                           dir == ASSOC_NEXT_KEY ? "method next"
                           : "method prev");
               break;
            }
         }

         if (a != NULL && vassoc_step(a->assoc->map, dir, &key)) {
            load_key(a->assoc->key, key, ptr);
            result = 1;
         }
      }
      break;

   case ASSOC_KEYS:
      result = get_handle(assoc_keys(a, args[2].integer));
      break;

   case ASSOC_VALUES:
      result = get_handle(assoc_values(a));
      break;

   case ASSOC_SAME_KEYS:
      result = assoc_same_keys(a, get_array(args[2].integer));
      break;

   default:
      should_not_reach_here();
   }

   args[0].integer = result;
   args[1].integer = 0;
}

void x_array_op(array_op_t op, jit_scalar_t *args)
{
   // The first element of the array is the operation and the result is
   // returned in the first two.  Operations which change an array return
   // the value to store in the variable.

   if (op >= ASSOC_NEW) {
      assoc_op(op, args);
      return;
   }

   const int64_t arg0 = args[1].integer;
   const int64_t arg1 = args[2].integer;
   const int64_t arg2 = args[3].integer;

   varray_t *a = get_array(arg0);
   int64_t result = arg0;

   switch (op) {
   case ARRAY_NEW:
      {
         // Number of elements, layout and table
         if (arg0 < 0)
            jit_msg(NULL, DIAG_FATAL, "the size of a dynamic array cannot be "
                    "%"PRIi64, arg0);

         const int64_t *table = NULL;
         if (arg1 & ARRAY_EMBEDDED)
            table = intern_table(args[3].pointer);

         result = get_handle(alloc_array(arg1, table, arg0, arg0));
      }
      break;

   case ARRAY_FILL:
      {
         // Default value and first element
         if (a == NULL)
            break;

         const size_t bytes = elem_bytes(a);
         for (int64_t i = arg2; i < a->count; i++)
            memcpy(elem_ptr(a, i), args[2].pointer, bytes);

         share_elems(a, arg2, a->count - arg2);
      }
      break;

   case ARRAY_SHARE:
      result = share_handle(arg0);
      break;

   case ARRAY_SHARE_VALUE:
      args[0].pointer = share_words(args[1].pointer, args[2].pointer);
      args[1] = args[4];   // Second plane
      return;

   case ARRAY_OWN:
      {
         // Called before a store to an element.  The first position after
         // the end of a queue can also be written and then there is a
         // pointer to the default value.
         const bool append =
            args[3].pointer != NULL && a != NULL && arg1 == a->count;

         if (a == NULL || arg1 < 0 || (arg1 >= a->count && !append)) {
            index_warning(a, arg1, "assignment");
            break;
         }

         a = own_array(a);
         if (append)
            memcpy(insert_elems(a, arg1, 1), args[3].pointer, elem_bytes(a));

         notify_change(a);
         result = get_handle(a);
      }
      break;

   case ARRAY_ASSIGN:
      {
         // Processes may be waiting for a change of the old object
         varray_t *new = get_array(arg1);
         if (a == NULL || a->watch == NULL || a == new) {
            result = arg1;
            break;
         }

         if (a->assoc != NULL) {
            const char *init = a->assoc->init;
            if (new == NULL)
               a->assoc = alloc_assoc(a->assoc->key, a->layout,
                                      a->table)->assoc;
            else {
               if (new->shared || new->pins > 0 || new->watch != NULL)
                  new = clone_array(new);

               a->assoc = new->assoc;
            }

            a->assoc->init = init;
         }
         else if (new == NULL) {
            a->base = a->data = NULL;
            a->size = 0;
         }
         else {
            if (new->shared || new->pins > 0 || new->watch != NULL)
               new = clone_array(new);

            a->base   = new->base;
            a->data   = new->data;
            a->size   = new->size;
            a->layout = new->layout;
            a->table  = new->table;
         }

         set_count(a, new == NULL ? 0 : new->count);
         notify_change(a);
      }
      break;

   case ARRAY_PUSH:
      {
         // Pointer to the value and first position
         a = own_array(a);
         char *p = insert_elems(a, arg2 ? 0 : a->count, 1);
         memcpy(p, args[2].pointer, elem_bytes(a));
         notify_change(a);
         result = get_handle(a);
      }
      break;

   case ARRAY_POP:
      {
         if (a == NULL || a->count == 0) {
            jit_msg(NULL, DIAG_WARN, "cannot remove an element from an empty "
                    "queue");
            break;
         }

         a = own_array(a);
         const int64_t pos = arg2 ? 0 : a->count - 1;
         memcpy(args[2].pointer, elem_ptr(a, pos), elem_bytes(a));
         remove_elems(a, pos, 1);
         notify_change(a);
         result = get_handle(a);
      }
      break;

   case ARRAY_INSERT:
      {
         if (arg1 < 0 || arg1 > a->count) {
            index_warning(a, arg1, "method insert");
            break;
         }

         a = own_array(a);
         char *p = insert_elems(a, arg1, 1);
         memcpy(p, args[3].pointer, elem_bytes(a));
         notify_change(a);
         result = get_handle(a);
      }
      break;

   case ARRAY_REMOVE:
      {
         if (a == NULL || arg1 < 0 || arg1 >= a->count) {
            index_warning(a, arg1, "method delete");
            break;
         }

         a = own_array(a);
         remove_elems(a, arg1, 1);
         notify_change(a);
         result = get_handle(a);
      }
      break;

   case ARRAY_TRIM:
      {
         // Bounded queue, see 1800-2023 section 7.10.5
         if (a == NULL || a->count <= arg1 + 1)
            break;

         jit_msg(NULL, DIAG_WARN, "elements after the largest index %"PRIi64
                 " of a bounded queue are discarded", arg1);

         a = own_array(a);
         remove_elems(a, arg1 + 1, a->count - arg1 - 1);
         result = get_handle(a);
      }
      break;

   case ARRAY_SLICE:
      {
         int64_t first = arg1, last = arg2;
         if (a == NULL || first == ARRAY_UNKNOWN || last == ARRAY_UNKNOWN) {
            result = 0;
            break;
         }

         first = MAX(first, 0);
         last = MIN(last, a->count - 1);

         if (first > last)
            result = 0;
         else
            result = get_handle(clone_part(a, first, last - first + 1));
      }
      break;

   case ARRAY_APPEND:
      {
         const varray_t *from = get_array(arg1);
         if (from == NULL || from->count == 0)
            break;

         a = own_array(a);
         const int64_t pos = a->count, count = from->count;
         char *p = insert_elems(a, pos, count);
         memcpy(p, from->data, count * elem_bytes(a));
         share_elems(a, pos, count);
         notify_change(a);
         result = get_handle(a);
      }
      break;

   case ARRAY_COPY:
      {
         // Copy the first elements to a new array
         const varray_t *from = get_array(arg1);
         if (a == NULL || from == NULL)
            break;

         const int64_t count = MIN(a->count, from->count);
         if (count > 0) {
            memcpy(a->data, from->data, count * elem_bytes(a));
            share_elems(a, 0, count);
         }
      }
      break;

   case ARRAY_CHECK:
      {
         const int64_t count = a == NULL ? 0 : a->count;
         if (arg1 < 0)
            jit_msg(NULL, DIAG_FATAL, "sorry, the condition of an expression "
                    "with dynamic arrays or queues has unknown bits");
         else if (count != arg1)
            jit_msg(NULL, DIAG_FATAL, "dynamic array with %"PRIi64" element%s "
                    "cannot be assigned to an array with %"PRIi64" elements",
                    count, count == 1 ? "" : "s", arg1);
      }
      break;

   case ARRAY_PIN:
      if (a != NULL) {
         a->pins += arg1;

         if (arg1 < 0)
            notify_change(a);   // May have been written directly
      }
      break;

   case ARRAY_WATCH:
      {
         // The variable always has the same object from now on
         if (a->shared || a->pins > 0)
            a = clone_array(a);

         a->watch = args[2].pointer;
         a->limit = 0;
         result = get_handle(a);
      }
      break;

   case ARRAY_ORDER:
      result = get_handle(order_array(a, arg1));
      break;

   case ARRAY_FORMAT:
      {
         // Pointer to the value, size of its scalars and type
         const format_src_t src = {
            .words     = args[1].pointer,
            .size      = arg1 >> 1,
            .fourstate = arg1 & 1,
         };

         LOCAL_TEXT_BUF tb = tb_new();
         format_value(tb, args[3].pointer, &src, 0);
         result = vstring_new(tb_get(tb), tb_len(tb));
      }
      break;

   case ARRAY_PICK:
      result = get_handle(pick_elems(a, get_array(arg1)));
      break;

   case ARRAY_BOUNDS:
      if (a != NULL) {
         a = own_array(a);
         a->fixed = true;
         a->left  = arg1;
         a->right = args[3].integer;
         result = get_handle(a);
      }
      break;

   default:
      should_not_reach_here();
   }

   args[0].integer = result;
   args[1].integer = 0;
}
