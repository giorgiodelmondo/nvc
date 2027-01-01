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
#include "rt/vstring.h"
#include "thread.h"

#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_BITS  12
#define CHUNK_SIZE  (1 << CHUNK_BITS)
#define MAX_CHUNKS  (1 << 16)
#define MAX_LENGTH  (1 << 28)

typedef struct {
   char     *text;
   uint32_t  len;
   uint32_t  hash;
} entry_t;

// Entries do not move so can be read without taking the lock
static entry_t    *chunks[MAX_CHUNKS];
static uint32_t    next_id = 1;
static uint32_t   *hashtab;
static size_t      hashtab_size;
static nvc_lock_t  lock;

static __thread text_buf_t *builder;

// Unsigned integer of any width: the first 64 significant bits, the number
// of bits after these and whether any of them is set
static __thread struct {
   uint64_t mantissa;
   int      exponent;
   bool     sticky;
} integer;

static entry_t *get_entry(vstring_t id)
{
   return &(chunks[id >> CHUNK_BITS][id & (CHUNK_SIZE - 1)]);
}

static uint32_t hash_bytes(const char *str, size_t len)
{
   uint32_t hash = UINT32_C(2166136261);
   for (size_t i = 0; i < len; i++)
      hash = (hash ^ (uint8_t)str[i]) * UINT32_C(16777619);

   return hash ^ (hash >> 15);
}

static void grow_table(void)
{
   const size_t new_size = hashtab_size == 0 ? 1024 : hashtab_size * 2;
   uint32_t *new_tab = xcalloc_array(new_size, sizeof(uint32_t));

   for (uint32_t id = 1; id < next_id; id++) {
      size_t slot = get_entry(id)->hash & (new_size - 1);
      while (new_tab[slot] != 0)
         slot = (slot + 1) & (new_size - 1);

      new_tab[slot] = id;
   }

   free(hashtab);
   hashtab = new_tab;
   hashtab_size = new_size;
}

vstring_t vstring_new(const char *str, size_t len)
{
   if (len == 0)
      return 0;

   const uint32_t hash = hash_bytes(str, len);

   SCOPED_LOCK(lock);

   if (next_id >= hashtab_size / 2)
      grow_table();

   size_t slot = hash & (hashtab_size - 1);
   for (; hashtab[slot] != 0; slot = (slot + 1) & (hashtab_size - 1)) {
      const entry_t *e = get_entry(hashtab[slot]);
      if (e->hash == hash && e->len == len && memcmp(e->text, str, len) == 0)
         return hashtab[slot];
   }

   const uint32_t id = next_id, chunk = id >> CHUNK_BITS;
   if (chunk >= MAX_CHUNKS)
      fatal("too many different strings");
   else if (chunks[chunk] == NULL)
      chunks[chunk] = xcalloc_array(CHUNK_SIZE, sizeof(entry_t));

   entry_t *e = get_entry(id);
   e->text = xmalloc(len + 1);
   e->len  = len;
   e->hash = hash;
   memcpy(e->text, str, len);
   e->text[len] = '\0';

   hashtab[slot] = id;
   next_id++;
   return id;
}

const char *vstring_get(vstring_t id, size_t *len)
{
   // The number may be wrong if a variable was changed with a command

   if (id == 0 || id >= next_id) {
      if (len != NULL)
         *len = 0;
      return "";
   }

   const entry_t *e = get_entry(id);
   if (len != NULL)
      *len = e->len;
   return e->text;
}

static text_buf_t *get_builder(void)
{
   if (builder == NULL)
      builder = tb_new();

   return builder;
}

static vstring_t finish_builder(void)
{
   text_buf_t *tb = get_builder();
   const vstring_t result = vstring_new(tb_get(tb), tb_len(tb));
   tb_rewind(tb);
   return result;
}

static uint64_t get_bits(const char *str, size_t len, size_t nth)
{
   // The last character is in the least significant bits

   uint64_t bits = 0;
   for (int i = 0; i < 8 && nth * 8 + i < len; i++)
      bits |= (uint64_t)(uint8_t)str[len - 1 - nth * 8 - i] << (i * 8);

   return bits;
}

static int compare(const char *a, const char *b, bool ignore_case)
{
   for (;; a++, b++) {
      int ac = (uint8_t)*a, bc = (uint8_t)*b;
      if (ignore_case) {
         ac = (uint8_t)tolower_iso88591(ac);
         bc = (uint8_t)tolower_iso88591(bc);
      }

      if (ac != bc)
         return ac < bc ? -1 : 1;
      else if (ac == '\0')
         return 0;
   }
}

static uint32_t parse_integer(const char *str, unsigned base)
{
   // See 1800-2023 section 6.16.9

   const bool negative = base == 10 && *str == '-';
   if (negative)
      str++;

   uint32_t value = 0;
   for (; *str != '\0'; str++) {
      unsigned digit;
      if (*str == '_')
         continue;
      else if (*str >= '0' && *str <= '9')
         digit = *str - '0';
      else if (*str >= 'a' && *str <= 'f')
         digit = *str - 'a' + 10;
      else if (*str >= 'A' && *str <= 'F')
         digit = *str - 'A' + 10;
      else
         break;

      if (digit >= base)
         break;

      value = value * base + digit;
   }

   return negative ? -value : value;
}

static double parse_real(const char *str)
{
   LOCAL_TEXT_BUF tb = tb_new();
   for (; *str != '\0'; str++) {
      if ((*str >= '0' && *str <= '9') || strchr("+-.eE", *str) != NULL)
         tb_append(tb, *str);
      else if (*str != '_' || tb_len(tb) == 0)
         break;
   }

   return strtod(tb_get(tb), NULL);
}

static vstring_t format_integer(uint32_t value, unsigned base)
{
   text_buf_t *tb = get_builder();
   assert(tb_len(tb) == 0);

   switch (base) {
   case 10:
      tb_printf(tb, "%"PRIi32, (int32_t)value);
      break;
   case 16:
      tb_printf(tb, "%"PRIx32, value);
      break;
   case 8:
      tb_printf(tb, "%"PRIo32, value);
      break;
   default:
      {
         int bit = 31;
         while (bit > 0 && !((value >> bit) & 1))
            bit--;
         for (; bit >= 0; bit--)
            tb_append(tb, '0' + ((value >> bit) & 1));
      }
      break;
   }

   return finish_builder();
}

static void add_word(uint64_t word, bool first)
{
   if (first) {
      integer.mantissa = word;
      integer.exponent = 0;
      integer.sticky = false;
      return;
   }

   const int shift = integer.mantissa == 0 ? 64 : __builtin_clzll(integer.mantissa);
   if (shift == 64)
      integer.mantissa = word;
   else if (shift > 0) {
      integer.mantissa = (integer.mantissa << shift) | (word >> (64 - shift));
      word <<= shift;
      integer.exponent += 64 - shift;
      integer.sticky = word != 0;
   }
   else {
      integer.exponent += 64;
      integer.sticky |= word != 0;
   }
}

static uint64_t real_to_word(double value, int nth)
{
   // Bits of the nearest integer, ties are rounded away from zero: see
   // 1800-2023 section 6.12.1

   if (!isfinite(value))
      return 0;

   int exp;
   const double whole = round(fabs(value));
   const uint64_t mantissa = ldexp(frexp(whole, &exp), 53);
   const int shift = exp - 53 - nth * 64;

   uint64_t word = 0;
   if (shift >= 0 && shift < 64)
      word = mantissa << shift;
   else if (shift < 0 && shift > -64)
      word = mantissa >> -shift;

   if (value >= 0)
      return word;

   // Two's complement: the carry reaches this word if all of those to the
   // right are zero
   for (int i = 0; i < nth; i++) {
      if (real_to_word(-value, i) != 0)
         return ~word;
   }

   return -word;
}

int64_t x_string_op(vstring_op_t op, const jit_scalar_t *args)
{
   switch (op) {
   case VSTRING_ADD_BITS:
      {
         // Characters with the value zero are ignored, see 1800-2023
         // section 6.16
         text_buf_t *tb = get_builder();
         const uint64_t bits = args[0].integer;
         for (int i = args[1].integer - 1; i >= 0; i--) {
            const char ch = (bits >> (i * 8)) & 0xff;
            if (ch != '\0')
               tb_append(tb, ch);
         }
         return 0;
      }

   case VSTRING_ADD_STRING:
      {
         text_buf_t *tb = get_builder();
         size_t len;
         const char *str = vstring_get(args[0].integer, &len);
         const int64_t count = args[1].integer;
         if (len > 0 && count > 0
             && count > (MAX_LENGTH - (int64_t)tb_len(tb)) / (int64_t)len) {
            tb_rewind(tb);
            jit_msg(NULL, DIAG_FATAL, "string is too long");
         }

         for (int64_t i = 0; len > 0 && i < count; i++)
            tb_catn(tb, str, len);
         return 0;
      }

   case VSTRING_FINISH:
      return finish_builder();

   case VSTRING_GET_BITS:
      {
         size_t len;
         const char *str = vstring_get(args[0].integer, &len);
         return get_bits(str, len, args[1].integer);
      }

   case VSTRING_COMPARE:
   case VSTRING_ICOMPARE:
      {
         const char *a = vstring_get(args[0].integer, NULL);
         const char *b = vstring_get(args[1].integer, NULL);
         return (uint32_t)compare(a, b, op == VSTRING_ICOMPARE);
      }

   case VSTRING_LEN:
      {
         size_t len;
         vstring_get(args[0].integer, &len);
         return len;
      }

   case VSTRING_GETC:
      {
         size_t len;
         const char *str = vstring_get(args[0].integer, &len);
         const int32_t nth = args[1].integer;
         return nth >= 0 && nth < len ? (uint8_t)str[nth] : 0;
      }

   case VSTRING_PUTC:
      {
         size_t len;
         const char *str = vstring_get(args[0].integer, &len);
         const int32_t nth = args[1].integer;
         const char ch = args[2].integer;
         if (nth < 0 || nth >= len || ch == '\0')
            return (vstring_t)args[0].integer;   // No change

         text_buf_t *tb = get_builder();
         tb_catn(tb, str, nth);
         tb_append(tb, ch);
         tb_catn(tb, str + nth + 1, len - nth - 1);
         return finish_builder();
      }

   case VSTRING_SUBSTR:
      {
         size_t len;
         const char *str = vstring_get(args[0].integer, &len);
         const int32_t first = args[1].integer, last = args[2].integer;
         if (first < 0 || last < first || last >= len)
            return 0;

         return vstring_new(str + first, last - first + 1);
      }

   case VSTRING_UPPER:
   case VSTRING_LOWER:
      {
         size_t len;
         const char *str = vstring_get(args[0].integer, &len);
         text_buf_t *tb = get_builder();
         for (size_t i = 0; i < len; i++) {
            char ch = str[i];
            if (op == VSTRING_UPPER && ch >= 'a' && ch <= 'z')
               ch -= 'a' - 'A';
            else if (op == VSTRING_LOWER && ch >= 'A' && ch <= 'Z')
               ch += 'a' - 'A';
            tb_append(tb, ch);
         }
         return finish_builder();
      }

   case VSTRING_PARSE_INT:
      return parse_integer(vstring_get(args[0].integer, NULL),
                           args[1].integer);

   case VSTRING_PARSE_REAL:
      {
         const jit_scalar_t result = {
            .real = parse_real(vstring_get(args[0].integer, NULL))
         };
         return result.integer;
      }

   case VSTRING_FORMAT_INT:
      return format_integer(args[0].integer, args[1].integer);

   case VSTRING_FORMAT_REAL:
      tb_printf(get_builder(), "%g", args[0].real);
      return finish_builder();

   case VSTRING_CHECK_SIZE:
      if (args[0].integer < 0)
         jit_msg(NULL, DIAG_FATAL, "the size of a dynamic array cannot be "
                 "%"PRIi64, args[0].integer);
      return args[0].integer;

   case VSTRING_SHORTREAL:
      {
         const jit_scalar_t result = { .real = (float)args[0].real };
         return result.integer;
      }

   case VSTRING_REAL_TO_BITS:
   case VSTRING_BITS_TO_REAL:
      return args[0].integer;

   case VSTRING_ADD_WORD:
      add_word(args[0].integer, args[1].integer);
      return 0;

   case VSTRING_WORDS_TO_REAL:
      {
         const double mantissa = integer.mantissa | integer.sticky;
         const jit_scalar_t result = {
            .real = ldexp(mantissa, integer.exponent)
         };
         return result.integer;
      }

   case VSTRING_REAL_TO_WORD:
      return real_to_word(args[0].real, args[1].integer);
   }

   should_not_reach_here();
}
