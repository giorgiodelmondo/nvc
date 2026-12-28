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
#include "jit/jit.h"
#include "rt/vassoc.h"
#include "rt/vstring.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

// The keys are stored in order in a list of chunks and a second list has
// the first key of each.  A search is two binary searches and the cost of
// moving the keys in one chunk is small compared to that of a cache miss.

#define MIN_CHUNK   8
#define MAX_CHUNK   256
#define MIN_BLOCK   4
#define MAX_BLOCK   256
#define BLOCK_BYTES 65536

typedef struct {
   uint32_t   count;
   uint32_t   capacity;
   char     **elems;
   uint64_t   keys[];
} chunk_t;

struct _vassoc {
   chunk_t    **chunks;
   uint64_t    *firsts;       // First key in each chunk
   uint32_t     nchunks;
   uint32_t     max_chunks;
   assoc_iter_t hint;         // Last key which was found
   array_key_t  kind;
   uint32_t     block_size;   // Number of elements in the next block
   size_t       elemsz;
   char        *free;         // List of removed elements
   char        *block;        // Next unused element
   size_t       avail;        // Number of elements in this block
};

static int compare_strings(uint64_t a, uint64_t b)
{
   if (a == b)
      return 0;   // Equal strings have the same number

   size_t alen, blen;
   const char *astr = vstring_get(a, &alen);
   const char *bstr = vstring_get(b, &blen);
   const int cmp = memcmp(astr, bstr, MIN(alen, blen));
   return cmp ?: (alen < blen ? -1 : alen > blen);
}

static int compare_wide(uint64_t a, uint64_t b)
{
   const wide_key_t *ak = (const wide_key_t *)(uintptr_t)a;
   const wide_key_t *bk = (const wide_key_t *)(uintptr_t)b;

   if (ak->nwords != bk->nwords)
      return ak->nwords < bk->nwords ? -1 : 1;

   for (size_t i = ak->nwords; i > 0; i--) {
      if (ak->words[i - 1] != bk->words[i - 1])
         return ak->words[i - 1] < bk->words[i - 1] ? -1 : 1;
   }

   return 0;
}

__attribute__((always_inline))
static inline int compare_keys(array_key_t kind, uint64_t a, uint64_t b)
{
   switch (kind) {
   case ARRAY_KEY_STRING: return compare_strings(a, b);
   case ARRAY_KEY_WIDE:   return compare_wide(a, b);
   default:               return a < b ? -1 : a > b;
   }
}

bool vassoc_same_key(const vassoc_t *m, uint64_t a, uint64_t b)
{
   return compare_keys(m->kind, a, b) == 0;
}

__attribute__((always_inline))
static inline uint32_t lower_bound(array_key_t kind, const uint64_t *keys,
                                   uint32_t count, uint64_t key)
{
   // Number of keys which are less than this one

   const uint64_t *base = keys;
   while (count > 0) {
      const uint32_t half = count / 2;
      if (compare_keys(kind, base[half], key) < 0) {
         base += half + 1;
         count -= half + 1;
      }
      else
         count = half;
   }

   return base - keys;
}

static inline uint32_t find_in(array_key_t kind, const uint64_t *keys,
                               uint32_t count, uint64_t key)
{
   switch (kind) {
   case ARRAY_KEY_STRING:
      return lower_bound(ARRAY_KEY_STRING, keys, count, key);
   case ARRAY_KEY_WIDE:
      return lower_bound(ARRAY_KEY_WIDE, keys, count, key);
   default:
      return lower_bound(ARRAY_KEY_UNSIGNED, keys, count, key);
   }
}

static bool is_key_at(const vassoc_t *m, uint32_t chunk, uint32_t pos,
                      uint64_t key)
{
   return chunk < m->nchunks && pos < m->chunks[chunk]->count
      && compare_keys(m->kind, m->chunks[chunk]->keys[pos], key) == 0;
}

static bool locate(vassoc_t *m, uint64_t key, assoc_iter_t *it)
{
   // Find the position of the key or the one where it can be inserted

   *it = m->hint;

   if (is_key_at(m, it->chunk, it->pos, key))
      return true;

   // Keys are often used in order
   if (is_key_at(m, it->chunk, it->pos + 1, key)) {
      it->pos++;
      m->hint = *it;
      return true;
   }

   it->chunk = it->pos = 0;

   if (m->nchunks == 0)
      return false;

   uint32_t nth = find_in(m->kind, m->firsts, m->nchunks, key);
   if (nth < m->nchunks && is_key_at(m, nth, 0, key)) {
      it->chunk = nth;
      m->hint = *it;
      return true;
   }
   else if (nth > 0)
      nth--;

   const chunk_t *c = m->chunks[nth];
   it->chunk = nth;
   it->pos = find_in(m->kind, c->keys, c->count, key);

   if (!is_key_at(m, it->chunk, it->pos, key))
      return false;

   m->hint = *it;
   return true;
}

static chunk_t *new_chunk(uint32_t capacity)
{
   const size_t keysz = capacity * sizeof(uint64_t);
   const size_t bytes =
      sizeof(chunk_t) + keysz + capacity * sizeof(char *);
   chunk_t *c = jit_mspace_alloc(bytes);
   memset(c, '\0', bytes);

   c->capacity = capacity;
   c->elems    = (char **)((char *)c->keys + keysz);
   return c;
}

static void copy_entries(chunk_t *to, uint32_t pos, const chunk_t *from,
                         uint32_t first, uint32_t count)
{
   memcpy(to->keys + pos, from->keys + first, count * sizeof(uint64_t));
   memcpy(to->elems + pos, from->elems + first, count * sizeof(char *));
}

static void insert_chunk(vassoc_t *m, uint32_t nth, chunk_t *c)
{
   if (m->nchunks == m->max_chunks) {
      const uint32_t max = MAX(4, m->max_chunks * 2);
      chunk_t **chunks = jit_mspace_alloc(max * sizeof(chunk_t *));
      uint64_t *firsts = jit_mspace_alloc(max * sizeof(uint64_t));
      memset(chunks, '\0', max * sizeof(chunk_t *));
      memset(firsts, '\0', max * sizeof(uint64_t));

      if (m->nchunks > 0) {
         memcpy(chunks, m->chunks, m->nchunks * sizeof(chunk_t *));
         memcpy(firsts, m->firsts, m->nchunks * sizeof(uint64_t));
      }

      m->chunks     = chunks;
      m->firsts     = firsts;
      m->max_chunks = max;
   }

   const uint32_t after = m->nchunks - nth;
   memmove(m->chunks + nth + 1, m->chunks + nth, after * sizeof(chunk_t *));
   memmove(m->firsts + nth + 1, m->firsts + nth, after * sizeof(uint64_t));

   m->chunks[nth] = c;
   m->firsts[nth] = c->keys[0];
   m->nchunks++;
}

static char *new_element(vassoc_t *m)
{
   if (m->free != NULL) {
      char *ptr = m->free;
      m->free = *(char **)ptr;
      memset(ptr, '\0', m->elemsz);
      return ptr;
   }

   if (m->avail == 0) {
      const size_t limit = MAX(1, BLOCK_BYTES / m->elemsz);
      const size_t count = MIN(m->block_size, limit);
      m->block = jit_mspace_alloc(count * m->elemsz);
      memset(m->block, '\0', count * m->elemsz);
      m->avail = count;
      m->block_size = MIN(m->block_size * 2, MAX_BLOCK);
   }

   char *ptr = m->block;
   if (--(m->avail) == 0)
      m->block = NULL;
   else
      m->block += m->elemsz;

   return ptr;
}

vassoc_t *vassoc_new(array_key_t kind, size_t elemsz)
{
   assert(elemsz >= sizeof(char *));

   vassoc_t *m = jit_mspace_alloc(sizeof(vassoc_t));
   memset(m, '\0', sizeof(vassoc_t));

   m->kind       = kind;
   m->elemsz     = elemsz;
   m->block_size = MIN_BLOCK;
   return m;
}

char *vassoc_find(vassoc_t *m, uint64_t key)
{
   assoc_iter_t it;
   if (locate(m, key, &it))
      return m->chunks[it.chunk]->elems[it.pos];
   else
      return NULL;
}

char *vassoc_insert(vassoc_t *m, uint64_t key)
{
   // The key must not be in the map.  Returns a pointer to the new element
   // with all bits set to zero.

   assoc_iter_t it;
   const bool have = locate(m, key, &it);
   assert(!have);
   (void)have;

   char *ptr = new_element(m);

   if (m->nchunks == 0) {
      chunk_t *c = new_chunk(MIN_CHUNK);
      c->keys[0] = key;
      insert_chunk(m, 0, c);
   }

   chunk_t *c = m->chunks[it.chunk];

   if (c->count == c->capacity && c->capacity < MAX_CHUNK) {
      chunk_t *new = new_chunk(c->capacity * 2);
      copy_entries(new, 0, c, 0, c->count);
      new->count = c->count;
      m->chunks[it.chunk] = c = new;
   }
   else if (c->count == c->capacity) {
      // Do not leave space if the keys are inserted in order
      const bool at_end = it.pos == c->count && it.chunk + 1 == m->nchunks;
      const uint32_t keep = at_end ? c->count : c->count / 2;

      chunk_t *new = new_chunk(MAX_CHUNK);
      copy_entries(new, 0, c, keep, c->count - keep);
      new->count = c->count - keep;
      if (at_end)
         new->keys[0] = key;

      insert_chunk(m, it.chunk + 1, new);

      // Do not keep objects referenced by the moved elements
      memset(c->keys + keep, '\0', new->count * sizeof(uint64_t));
      memset(c->elems + keep, '\0', new->count * sizeof(char *));
      c->count = keep;

      if (at_end || it.pos > keep) {
         it.chunk++;
         it.pos -= keep;
         c = new;
      }
   }

   const uint32_t after = c->count - it.pos;
   memmove(c->keys + it.pos + 1, c->keys + it.pos, after * sizeof(uint64_t));
   memmove(c->elems + it.pos + 1, c->elems + it.pos, after * sizeof(char *));

   c->keys[it.pos]  = key;
   c->elems[it.pos] = ptr;
   c->count++;

   m->firsts[it.chunk] = c->keys[0];
   m->hint = it;
   return ptr;
}

bool vassoc_remove(vassoc_t *m, uint64_t key, bool reuse)
{
   assoc_iter_t it;
   if (!locate(m, key, &it))
      return false;

   chunk_t *c = m->chunks[it.chunk];
   char *ptr = c->elems[it.pos];

   const uint32_t after = --(c->count) - it.pos;
   memmove(c->keys + it.pos, c->keys + it.pos + 1, after * sizeof(uint64_t));
   memmove(c->elems + it.pos, c->elems + it.pos + 1, after * sizeof(char *));
   c->keys[c->count]  = 0;
   c->elems[c->count] = NULL;

   if (c->count > 0)
      m->firsts[it.chunk] = c->keys[0];
   else {
      const uint32_t rest = --(m->nchunks) - it.chunk;
      memmove(m->chunks + it.chunk, m->chunks + it.chunk + 1,
              rest * sizeof(chunk_t *));
      memmove(m->firsts + it.chunk, m->firsts + it.chunk + 1,
              rest * sizeof(uint64_t));
      m->chunks[m->nchunks] = NULL;
      m->firsts[m->nchunks] = 0;
   }

   if (reuse) {
      memset(ptr, '\0', m->elemsz);
      *(char **)ptr = m->free;
      m->free = ptr;
   }

   return true;
}

bool vassoc_step(vassoc_t *m, assoc_dir_t dir, uint64_t *key)
{
   // The key does not have to be in the map

   if (m->nchunks == 0)
      return false;

   assoc_iter_t it = {};
   switch (dir) {
   case ASSOC_FIRST_KEY:
      break;
   case ASSOC_LAST_KEY:
      it.chunk = m->nchunks - 1;
      it.pos = m->chunks[it.chunk]->count - 1;
      break;
   case ASSOC_NEXT_KEY:
      if (locate(m, *key, &it))
         it.pos++;

      if (it.pos == m->chunks[it.chunk]->count) {
         it.pos = 0;
         if (++(it.chunk) == m->nchunks)
            return false;
      }
      break;
   case ASSOC_PREV_KEY:
      locate(m, *key, &it);

      if (it.pos > 0)
         it.pos--;
      else if (it.chunk == 0)
         return false;
      else {
         it.chunk--;
         it.pos = m->chunks[it.chunk]->count - 1;
      }
      break;
   }

   *key = m->chunks[it.chunk]->keys[it.pos];
   m->hint = it;
   return true;
}

bool vassoc_next(const vassoc_t *m, assoc_iter_t *it, uint64_t *key,
                 char **elem)
{
   // Visit all the elements in the order of the keys, IT is initially zero

   if (it->chunk == m->nchunks)
      return false;

   const chunk_t *c = m->chunks[it->chunk];
   *key  = c->keys[it->pos];
   *elem = c->elems[it->pos];

   if (++(it->pos) == c->count) {
      it->pos = 0;
      it->chunk++;
   }

   return true;
}
