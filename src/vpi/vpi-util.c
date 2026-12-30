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
#include "debug.h"
#include "diag.h"
#include "option.h"
#include "printf.h"
#include "vlog/vlog-number.h"
#include "vpi/vpi-priv.h"

#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static __thread s_vpi_error_info last_error;

void vpi_trace(const char *func, const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);

   fprintf(stderr, "VPI: %s ", func);
   vfprintf(stderr, fmt, ap);
   fprintf(stderr, "\n");

   va_end(ap);
}

void vpi_error(PLI_INT32 sev, const loc_t *loc, const char *fmt, ...)
{
   last_error.level = sev;
   last_error.state = vpiRun;

   if (!loc_invalid_p(loc)) {
      last_error.file = (char *)loc_file_str(loc);
      last_error.line = loc->first_line;
   }

   free(last_error.message);

   va_list ap;
   va_start(ap, fmt);
   last_error.message = xvasprintf(fmt, ap);
   va_end(ap);

   static const diag_level_t map[] = {
      [vpiNotice] = DIAG_NOTE,
      [vpiWarning] = DIAG_WARN,
      [vpiError] = DIAG_ERROR,
      [vpiSystem] = DIAG_ERROR,
      [vpiInternal] = DIAG_FATAL,
   };

   if (!opt_get_int(OPT_PLI_DEBUG))
      return;

   // Also report the error as a diagnostic for debugging

   diag_t *d = diag_new(sev < ARRAY_LEN(map) ? map[sev] : DIAG_ERROR, loc);
   diag_printf(d, "%s", last_error.message);

   debug_info_t *trace = debug_capture();

   const debug_frame_t *last_prog = NULL, *first_lib = NULL;
   const int nframes = debug_count_frames(trace);
   for (int i = 0; i < nframes; i++) {
      const debug_frame_t *f = debug_get_frame(trace, i);
      if (f->kind == FRAME_PROG)
         last_prog = f;
      else if (f->kind == FRAME_LIB) {
         first_lib = f;
         break;
      }
   }

   if (last_prog != NULL && last_prog->symbol != NULL
       && strncmp(last_prog->symbol, "vhpi", 4) == 0)
      diag_hint(d, NULL, "in call to VHPI function $bold$%s$$",
                last_prog->symbol);

   if (first_lib != NULL && first_lib->symbol != NULL
       && first_lib->srcfile != NULL)
      diag_hint(d, NULL, "called from user function $bold$%s$$ "
                "at %s:%d", first_lib->symbol,
                first_lib->srcfile, first_lib->lineno);

   debug_free(trace);

   diag_emit(d);
}

void vpi_clear_error(void)
{
   last_error.level = 0;

   free(last_error.message);
   last_error.message = 0;
}

static char format_unknown(uint64_t abits, uint64_t bbits, uint64_t mask)
{
   // Upper case means that only some of the bits are unknown, see
   // 1800-2023 section 21.2.1.4
   const uint64_t x = abits & bbits, z = ~abits & bbits;
   if (x == mask)
      return 'x';
   else if (z == mask)
      return 'z';
   else
      return x != 0 ? 'X' : 'Z';
}

static void format_digits(int size, int nbits, const uint64_t *abits,
                          const uint64_t *bbits, text_buf_t *tb)
{
   for (int i = (size + nbits - 1) / nbits - 1; i >= 0; i--) {
      unsigned a = 0, b = 0, mask = 0;
      for (int j = 0, bit = i * nbits; j < nbits && bit < size; j++, bit++) {
         a |= ((abits[bit / 64] >> (bit % 64)) & 1) << j;
         b |= ((bbits[bit / 64] >> (bit % 64)) & 1) << j;
         mask |= 1 << j;
      }

      if (b == 0)
         tb_append(tb, "0123456789abcdef"[a]);
      else
         tb_append(tb, format_unknown(a, b, mask));
   }
}

void vpi_format_number(int size, bool is_signed, const uint64_t *abits,
                       const uint64_t *bbits, s_vpi_value *val,
                       text_buf_t *tb)
{
   const int nwords = (size + 63) / 64;
   bool is_defined = true;
   for (int i = 0; i < nwords; i++)
      is_defined &= (bbits[i] == 0);

   switch (val->format) {
   case vpiBinStrVal:
      for (int i = size - 1; i >= 0; i--) {
         const vlog_logic_t bit =
            ((bbits[i / 64] >> (i % 64)) & 1) << 1
            | ((abits[i / 64] >> (i % 64)) & 1);
         static const char map[] = "01zx";
         tb_append(tb, map[bit]);
      }
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiDecStrVal:
      if (is_defined)
         vec2_itoa(size, abits, is_signed, tb);
      else {
         char ch = '\0';
         for (int i = 0; i < nwords; i++) {
            const uint64_t mask = i == nwords - 1 && size % 64 != 0
               ? (UINT64_C(1) << (size % 64)) - 1 : UINT64_MAX;
            const char word = (bbits[i] & mask) == 0 ? '\0'
               : format_unknown(abits[i] & mask, bbits[i] & mask, mask);

            if (i == 0)
               ch = word;
            else if (word != ch) {
               // Some of the bits are different
               const bool is_x = toupper_iso88591(ch) == 'X'
                  || toupper_iso88591(word) == 'X';
               ch = is_x ? 'X' : 'Z';
            }
         }
         tb_append(tb, ch);
      }
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiHexStrVal:
      format_digits(size, 4, abits, bbits, tb);
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiOctStrVal:
      format_digits(size, 3, abits, bbits, tb);
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiStringVal:
      for (int i = (size - 1) & ~7, empty = true; i >= 0; i -= 8) {
         const uint64_t word = abits[i / 64] & ~bbits[i / 64];
         const uint8_t byte = word >> (i % 64);
         if (byte != 0)
            tb_append(tb, byte);
         else if (!empty)
            tb_append(tb, ' ');
         empty &= byte == 0;   // Leading zeros are not part of the string
      }
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiVectorVal:
      for (int i = 0; i < size; i += 32) {
         const uint32_t mask =
            size - i < 32 ? (UINT32_C(1) << (size - i)) - 1 : UINT32_MAX;
         const s_vpi_vecval vec = {
            .aval = (abits[i / 64] >> (i % 64)) & mask,
            .bval = (bbits[i / 64] >> (i % 64)) & mask,
         };
         tb_catn(tb, (const char *)&vec, sizeof(vec));
      }
      val->value.vector = (s_vpi_vecval *)tb_get(tb);
      break;

   case vpiIntVal:
      if (is_defined) {
         uint32_t bits = abits[0];
         if (is_signed && size > 0 && size < 32)
            val->value.integer = ((int32_t)bits << (32 - size)) >> (32 - size);
         else
            val->value.integer = bits;
      }
      else
         val->value.integer = 0;
      break;

   case vpiRealVal:
      val->value.real = vec4_itor(size, is_signed, abits, bbits);
      break;

   default:
      vpi_error(vpiError, NULL, "unsupported number format %d", val->format);
      break;
   }
}

void vpi_format_strength(uint8_t value, s_vpi_value *val)
{
   // See T_NET_VALUE in the NVC.VERILOG package for the encoding

   static s_vpi_strengthval st;

   const int strength1 = value >> 5, strength0 = (value >> 2) & 7;
   const bool is_net = strength0 != 0 || strength1 != 0;

   switch (value & 3) {
   case 0:
      st.logic = vpi0;
      st.s0 = st.s1 = is_net ? strength0 : 6;
      break;
   case 1:
      st.logic = vpi1;
      st.s0 = st.s1 = is_net ? strength1 : 6;
      break;
   case 2:
      st.logic = vpiZ;
      st.s0 = st.s1 = 0;
      break;
   case 3:
      st.logic = vpiX;
      st.s0 = is_net ? strength0 : 6;
      st.s1 = is_net ? strength1 : 6;
      break;
   }

   val->value.strength = &st;
}

void vpi_format_real(double value, s_vpi_value *val, text_buf_t *tb)
{
   const int64_t ivalue = isfinite(value) ? round(value) : 0;
   const uint64_t uvalue = ivalue;

   switch (val->format) {
   case vpiBinStrVal:
      if (ivalue < 0) {
         for (int i = 63; i >= 0; i--)
            tb_append(tb, !!(uvalue & (UINT64_C(1) << i)) ? '1' : '0');
      }
      else if (uvalue == 0)
         tb_append(tb, '0');
      else {
         int bit = 63;
         while (!(uvalue & (UINT64_C(1) << bit)))
            bit--;

         for (; bit >= 0; bit--)
            tb_append(tb, !!(uvalue & (UINT64_C(1) << bit)) ? '1' : '0');
      }
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiDecStrVal:
      if (ivalue == 0 && signbit(value))
         tb_cat(tb, "-0");
      else
         tb_printf(tb, "%"PRIi64, ivalue);
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiHexStrVal:
      tb_printf(tb, "%"PRIx64, uvalue);
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiOctStrVal:
      tb_printf(tb, "%"PRIo64, uvalue);
      val->value.str = (PLI_BYTE8 *)tb_get(tb);
      break;

   case vpiIntVal:
      val->value.integer = isfinite(value) ? ivalue : 0;
      break;

   case vpiRealVal:
      val->value.real = value;
      break;

   default:
      vpi_error(vpiError, NULL, "unsupported real format %d", val->format);
      break;
   }
}

static bool parse_radix_digits(const char *str, int nbits, int size,
                               uint64_t *abits, uint64_t *bbits)
{
   for (int i = strlen(str) - 1, bit = 0; i >= 0; i--) {
      unsigned digit = 0;
      bool aval = false, bval = false;
      switch (str[i]) {
      case '0'...'9': digit = str[i] - '0'; break;
      case 'a'...'f': digit = 10 + str[i] - 'a'; break;
      case 'A'...'F': digit = 10 + str[i] - 'A'; break;
      case 'x':
      case 'X': aval = bval = true; break;
      case 'z':
      case 'Z':
      case '?': bval = true; break;
      case '_': continue;
      default: digit = UINT_MAX; break;
      }

      if (digit >= (1u << nbits)) {
         vpi_error(vpiError, NULL, "invalid character %c in %s string",
                   str[i], nbits == 1 ? "binary"
                   : (nbits == 3 ? "octal" : "hex"));
         return false;
      }

      for (int j = 0; j < nbits && bit < size; j++, bit++) {
         const uint64_t mask = UINT64_C(1) << (bit % 64);
         if (aval || (digit & (1 << j)))
            abits[bit / 64] |= mask;
         if (bval)
            bbits[bit / 64] |= mask;
      }
   }

   return true;
}

static bool parse_decimal_digits(const char *str, int nwords, uint64_t *abits,
                                 uint64_t *bbits)
{
   const bool negate = *str == '-';
   if (*str == '-' || *str == '+')
      str++;

   if (strchr("xXzZ?", *str) != NULL && *str != '\0') {
      const bool is_x = *str == 'x' || *str == 'X';
      for (int i = 0; i < nwords; i++) {
         abits[i] = is_x ? UINT64_MAX : 0;
         bbits[i] = UINT64_MAX;
      }
      return true;
   }

   for (; *str; str++) {
      if (*str == '_')
         continue;
      else if (!isdigit_iso88591(*str)) {
         vpi_error(vpiError, NULL, "invalid character %c in decimal string",
                   *str);
         return false;
      }

      // Multiply by ten and add the next digit
      uint64_t carry = *str - '0';
      for (int i = 0; i < nwords; i++) {
         const __uint128_t r = (__uint128_t)abits[i] * 10 + carry;
         abits[i] = r;
         carry = r >> 64;
      }
   }

   if (negate) {
      bool carry = true;
      for (int i = 0; i < nwords; i++) {
         abits[i] = ~abits[i] + carry;
         carry = carry && abits[i] == 0;
      }
   }

   return true;
}

bool vpi_parse_number(const s_vpi_value *val, int size, uint64_t *abits,
                      uint64_t *bbits)
{
   const int nwords = (size + 63) / 64;
   for (int i = 0; i < nwords; i++)
      abits[i] = bbits[i] = 0;

   bool ok = true;
   switch (val->format) {
   case vpiIntVal:
      abits[0] = (uint32_t)val->value.integer;
      break;

   case vpiTimeVal:
      abits[0] = (uint64_t)val->value.time->high << 32 | val->value.time->low;
      break;

   case vpiRealVal:
      abits[0] = isfinite(val->value.real) ? llround(val->value.real) : 0;
      for (int i = 1; i < nwords; i++)
         abits[i] = val->value.real < 0 ? UINT64_MAX : 0;
      break;

   case vpiVectorVal:
      for (int i = 0; i < (size + 31) / 32; i++) {
         const s_vpi_vecval *v = &(val->value.vector[i]);
         abits[i / 2] |= (uint64_t)(uint32_t)v->aval << (i % 2 * 32);
         bbits[i / 2] |= (uint64_t)(uint32_t)v->bval << (i % 2 * 32);
      }
      break;

   case vpiStringVal:
      {
         const char *str = val->value.str;
         const size_t len = strlen(str);
         for (size_t i = 0; i < len && i * 8 < size; i++)
            abits[i / 8] |= (uint64_t)(uint8_t)str[len - 1 - i] << (i % 8 * 8);
      }
      break;

   case vpiDecStrVal:
      ok = parse_decimal_digits(val->value.str, nwords, abits, bbits);
      break;

   case vpiBinStrVal:
      ok = parse_radix_digits(val->value.str, 1, size, abits, bbits);
      break;

   case vpiOctStrVal:
      ok = parse_radix_digits(val->value.str, 3, size, abits, bbits);
      break;

   case vpiHexStrVal:
      ok = parse_radix_digits(val->value.str, 4, size, abits, bbits);
      break;

   default:
      vpi_error(vpiError, NULL, "unsupported format %d", val->format);
      return false;
   }

   if (size % 64 != 0) {
      const uint64_t mask = (UINT64_C(1) << (size % 64)) - 1;
      abits[nwords - 1] &= mask;
      bbits[nwords - 1] &= mask;
   }

   return ok;
}

bool vpi_parse_real(const s_vpi_value *val, double *real)
{
   switch (val->format) {
   case vpiRealVal:
      *real = val->value.real;
      return true;

   case vpiIntVal:
      *real = val->value.integer;
      return true;

   default:
      {
         uint64_t abits[1], bbits[1];
         if (!vpi_parse_number(val, 64, abits, bbits))
            return false;

         *real = bbits[0] == 0 ? (int64_t)abits[0] : 0.0;
         return true;
      }
   }
}

DLLEXPORT
PLI_INT32 vpi_chk_error(p_vpi_error_info error_info_p)
{
   if (error_info_p != NULL)
      *error_info_p = last_error;

   return last_error.level;
}

DLLEXPORT
PLI_INT32 vpi_vprintf(PLI_BYTE8 *format, va_list ap)
{
   char *buf LOCAL = xvasprintf(format, ap);
   const size_t len = strlen(buf);
   ostream_write(nvc_stdout(), buf, len);
   return len;
}

DLLEXPORT
PLI_INT32 vpi_printf(PLI_BYTE8 *format, ...)
{
   va_list ap;
   va_start(ap, format);
   const PLI_INT32 nchars = vpi_vprintf(format, ap);
   va_end(ap);
   return nchars;
}

DLLEXPORT
PLI_INT32 vpi_flush(void)
{
   fflush(stdout);
   return 0;
}
