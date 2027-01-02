//
//  Copyright (C) 2024-2026  Nick Gasson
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
#include "diag.h"
#include "ident.h"
#include "jit/jit.h"
#include "rt/fileio.h"
#include "option.h"
#include "printf.h"
#include "rt/model.h"
#include "rt/structs.h"
#include "svrand.h"
#include "thread.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"
#include "vpi/vpi-model.h"
#include "vpi/vpi-priv.h"

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#ifdef __MINGW32__
#include <share.h>
#endif

// A descriptor with this bit set is one file opened with a mode, the
// others are a set of files with one bit each
#define FD_FLAG UINT32_C(0x80000000)

#define FD_STDIN  (FD_FLAG | 0)
#define FD_STDOUT (FD_FLAG | 1)
#define FD_STDERR (FD_FLAG | 2)

#define MCD_STDOUT 1
#define MCD_STDERR 2
#define MCD_FIRST  1      // Number of the first bit used for files
#define MCD_BITS   31

typedef struct {
   FILE *file;
   bool  writing;    // The last operation was a write
   int   error;      // From a failed $fseek or $rewind
} open_file_t;

static open_file_t *fd_files;
static unsigned     num_fds;
static FILE        *mcd_files[MCD_BITS];
static int          last_error;

static int32_t random_seed;
static int32_t urandom_seed;
static bool    random_init;

typedef struct {
   FILE       *file;
   const char *str;
   size_t      pos;
   bool        eof;
} scan_src_t;

typedef struct {
   int   units;        // Power of ten seconds or INT_MIN for the precision
   int   precision;    // Digits after the decimal point
   char *suffix;
   int   min_width;
} time_format_t;

#define MAX_TIME_PRECISION 100
#define MAX_FORMAT_CHARS   512

static time_format_t time_format = {
   .units     = INT_MIN,
   .precision = 0,
   .suffix    = NULL,
   .min_width = 20,
};

typedef struct {
   int  width;       // Or -1 if not given
   int  precision;   // Or -1 if not given
   bool left;        // Left justify
   bool upper;       // The conversion is an upper case letter
   char pad;
} format_spec_t;

static const format_spec_t default_spec = { -1, -1, false, false, ' ' };

static void format_padded(ostream_t *out, const char *str, size_t len,
                          int width, const format_spec_t *spec)
{
   // Shorter strings are padded to the minimum width

   for (int i = len; !spec->left && i < width; i++)
      ostream_putc(out, spec->pad);

   ostream_write(out, str, len);

   for (int i = len; spec->left && i < width; i++)
      ostream_putc(out, ' ');
}

static void format_string(ostream_t *out, vpiHandle it,
                          const format_spec_t *spec)
{
   vpiHandle arg = vpi_scan(it);
   if (arg == NULL)
      return;

   s_vpi_value argval = { .format = vpiStringVal };
   if (vpi_is_real(arg))
      argval.format = vpiDecStrVal;

   vpi_get_value(arg, &argval);

   if (!vpi_chk_error(NULL)) {
      const char *str = argval.value.str;

      // Without a width the leading zeros are replaced by spaces
      int width = spec->width;
      if (width < 0 && !vpi_is_real(arg) && !vpi_is_formatted(arg))
         width = vpi_get(vpiSize, arg) / 8;

      format_padded(out, str, strlen(str), width, spec);
   }

   vpi_release_handle(arg);
}

static int calc_dec_size(int nr_bits, bool is_signed)
{
   // From Icarus Verilog vpi/sys_display.c
   if (is_signed) --nr_bits;
   int r = (nr_bits * 146L + 484) / 485;
   if (is_signed) ++r;
   return r;
}

static void format_radix_string(ostream_t *out, const char *str,
                                const format_spec_t *spec)
{
   // The number of digits only depends on the size of the argument
   // unless there is a width, see 1800-2023 section 21.2.1.3

   if (spec->width >= 0) {
      while (str[0] == '0' && str[1] != '\0')
         str++;
   }

   const format_spec_t zeros = {
      .width = spec->width,
      .left  = spec->left,
      .pad   = '0'
   };
   format_padded(out, str, strlen(str), spec->width, &zeros);
}

static void format_real(ostream_t *out, vpiHandle arg, char conv,
                        const format_spec_t *spec)
{
   s_vpi_value argval = { .format = vpiRealVal };
   vpi_get_value(arg, &argval);

   if (vpi_chk_error(NULL))
      return;

   if (spec->upper && conv != 'f')
      conv = toupper_iso88591(conv);

   char fmt[16];
   checked_sprintf(fmt, sizeof(fmt), "%%%s%s*%s%c", spec->left ? "-" : "",
                   spec->pad == '0' ? "0" : "",
                   spec->precision >= 0 ? ".*" : "", conv);

   const int width = MAX(spec->width, 0);
   char *str LOCAL = spec->precision >= 0
      ? xasprintf(fmt, width, spec->precision, argval.value.real)
      : xasprintf(fmt, width, argval.value.real);
   ostream_puts(out, str);
}

static int64_t time_pow10(int n)
{
   int64_t r = 1;
   for (; n > 0; n--)
      r *= 10;
   return r;
}

static void format_time_digits(text_buf_t *tb, const char *digits, int shift,
                               int precision)
{
   // Print the decimal number multiplied by ten to the power of shift and
   // rounded to precision decimal places: it can have any number of digits

   LOCAL_TEXT_BUF num = tb_new();
   tb_append(num, '0');    // For the carry
   tb_repeat(num, '0', precision);
   tb_cat(num, digits);

   int len = tb_len(num);
   shift += precision;
   if (shift >= 0) {
      tb_repeat(num, '0', shift);
      len += shift;
   }
   else
      len += shift;

   char *str LOCAL = tb_claim(num);

   if (len <= precision) {
      // Too small for the last digit
      tb_append(tb, '0');
      if (precision > 0) {
         tb_append(tb, '.');
         tb_repeat(tb, '0', precision);
      }
      return;
   }

   if (shift < 0 && str[len] >= '5') {
      int i = len - 1;
      for (; i > 0 && str[i] == '9'; i--)
         str[i] = '0';
      str[i]++;
   }

   str[len] = '\0';

   const int point = len - precision;
   int start = 0;
   while (start + 1 < point && str[start] == '0')
      start++;

   tb_catn(tb, str + start, point - start);

   if (precision > 0) {
      tb_append(tb, '.');
      tb_cat(tb, str + point);
   }
}

static void format_time(ostream_t *out, vpiHandle arg,
                        const format_spec_t *spec)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   const int unit_exp = vpi_get(vpiTimeUnit, call);
   vpi_release_handle(call);

   const int units = time_format.units != INT_MIN
      ? time_format.units : vpi_get(vpiTimePrecision, NULL);

   // The argument is in the time unit of the module containing the call
   const int64_t unit = time_pow10(unit_exp + 15);
   const int64_t scale = time_pow10(units + 15);

   s_vpi_value argval = { .format = vpiDecStrVal };
   vpi_get_value(arg, &argval);
   if (vpi_chk_error(NULL))
      return;

   text_buf_t *tb = tb_new();

   char *str LOCAL = xstrdup(argval.value.str);
   const bool neg = str[0] == '-';
   const size_t ndigits = strspn(str + neg, "0123456789");

   if (ndigits == 0 || str[neg + ndigits] != '\0')
      tb_cat(tb, str);   // Unknown value
   else {
      double real = 0.0;
      bool is_integer = true;
      if (vpi_is_real(arg)) {
         // The decimal string is rounded
         s_vpi_value realval = { .format = vpiRealVal };
         vpi_get_value(arg, &realval);

         real = realval.value.real;
         is_integer = real == strtod(str, NULL);
      }

      if (is_integer) {
         if (neg && strspn(str + neg, "0") != ndigits)
            tb_append(tb, '-');

         format_time_digits(tb, str + neg, unit_exp - units,
                            time_format.precision);
      }
      else
         tb_printf(tb, "%.*f", time_format.precision, real * unit / scale);
   }

   const char *suffix = time_format.suffix ?: "";
   tb_cat(tb, suffix);

   const int width = spec->width >= 0 ? spec->width : time_format.min_width;
   const format_spec_t spaces = { .left = spec->left, .pad = ' ' };

   format_padded(out, tb_get(tb), tb_len(tb), width, &spaces);

   tb_free(tb);
}

static void format_strength(ostream_t *out, vpiHandle arg)
{
   // See 1800-2023 section 21.2.1.5

   s_vpi_value argval = { .format = vpiStrengthVal };
   vpi_get_value(arg, &argval);

   if (vpi_chk_error(NULL)) {
      jit_msg(NULL, DIAG_WARN, "argument of format specifier '%%v' must be "
              "a net, a variable or a single bit of a net");
      return;
   }

   static const char *names[] = {
      "Hi", "Sm", "Me", "We", "La", "Pu", "St", "Su"
   };

   const s_vpi_strengthval *st = argval.value.strength;
   switch (st->logic) {
   case vpi0:
   case vpi1:
      ostream_puts(out, names[st->s0 & 7]);
      ostream_putc(out, st->logic == vpi0 ? '0' : '1');
      break;
   case vpiZ:
      ostream_puts(out, "HiZ");
      break;
   default:
      if (st->s0 == st->s1)
         nvc_fprintf(out, "%sX", names[st->s0 & 7]);
      else if (st->s1 == 0)
         nvc_fprintf(out, "%sL", names[st->s0 & 7]);
      else if (st->s0 == 0)
         nvc_fprintf(out, "%sH", names[st->s1 & 7]);
      else
         nvc_fprintf(out, "%d%dX", st->s0, st->s1);
      break;
   }
}

static void format_binary(ostream_t *out, vpiHandle arg, char conv)
{
   // Unformatted words of 32 bits in the byte order of the machine, see
   // 1800-2023 section 21.2.1.1

   if (vpi_is_real(arg)) {
      jit_msg(NULL, DIAG_WARN, "argument of format specifier '%%%c' cannot be "
              "a real number", conv);
      return;
   }

   s_vpi_value argval = { .format = vpiVectorVal };
   vpi_get_value(arg, &argval);

   if (vpi_chk_error(NULL))
      return;

   const int nwords = (vpi_get(vpiSize, arg) + 31) / 32;
   for (int i = 0; i < nwords; i++) {
      const s_vpi_vecval *v = &(argval.value.vector[i]);
      if (conv == 'z')
         ostream_write(out, (const char *)v, sizeof(s_vpi_vecval));
      else {
         const PLI_UINT32 known = v->aval & ~v->bval;
         ostream_write(out, (const char *)&known, sizeof(known));
      }
   }
}

static void format_radix(ostream_t *out, vpiHandle arg, char radix,
                         const format_spec_t *spec)
{
   switch (radix) {
   case 't':
      format_time(out, arg, spec);
      break;
   case 'd':
      {
         s_vpi_value argval = { .format = vpiDecStrVal };
         vpi_get_value(arg, &argval);

         if (!vpi_chk_error(NULL)) {
            const int nbits = vpi_get(vpiSize, arg);
            const bool is_signed = vpi_get(vpiSigned, arg);
            const int width = spec->width >= 0
               ? spec->width : calc_dec_size(nbits, is_signed);

            format_padded(out, argval.value.str, strlen(argval.value.str),
                          width, spec);
         }
      }
      break;
   case 'x':
   case 'h':
   case 'b':
   case 'o':
      {
         s_vpi_value argval = {
            .format = radix == 'b' ? vpiBinStrVal
               : (radix == 'o' ? vpiOctStrVal : vpiHexStrVal)
         };
         vpi_get_value(arg, &argval);

         if (!vpi_chk_error(NULL))
            format_radix_string(out, argval.value.str, spec);
      }
      break;
   case 'e':
   case 'f':
   case 'g':
      format_real(out, arg, radix, spec);
      break;
   case 'v':
      format_strength(out, arg);
      break;
   case 'u':
   case 'z':
      format_binary(out, arg, radix);
      break;
   }
}

static void format_number(ostream_t *out, vpiHandle it, char radix,
                          const format_spec_t *spec)
{
   vpiHandle arg = vpi_scan(it);
   if (arg == NULL)
      return;

   format_radix(out, arg, radix, spec);
   vpi_release_handle(arg);
}

static void format_char(ostream_t *out, vpiHandle it,
                        const format_spec_t *spec)
{
   vpiHandle arg = vpi_scan(it);
   if (arg == NULL)
      return;

   s_vpi_value argval = { .format = vpiIntVal };
   vpi_get_value(arg, &argval);

   if (!vpi_chk_error(NULL)) {
      const char ch = argval.value.integer;
      format_padded(out, &ch, 1, spec->width, spec);
   }

   vpi_release_handle(arg);
}

static void format_pattern(ostream_t *out, vpiHandle it,
                           const format_spec_t *spec)
{
   // See 1800-2023 section 21.2.1.7.  The arguments are formatted before the
   // call unless the format string is not a constant.

   vpiHandle arg = vpi_scan(it);
   if (arg == NULL)
      return;

   LOCAL_TEXT_BUF tb = tb_new();

   s_vpi_value argval = { .format = vpiStringVal };
   if (vpi_is_pattern(arg)) {
      vpi_get_value(arg, &argval);
      tb_cat(tb, argval.value.str);
   }
   else if (vpi_is_formatted(arg) || vpi_is_string(arg)) {
      vpi_get_value(arg, &argval);
      tb_printf(tb, "\"%s\"", argval.value.str);
   }
   else if (vpi_is_real(arg)) {
      argval.format = vpiRealVal;
      vpi_get_value(arg, &argval);
      tb_printf(tb, "%g", argval.value.real);
   }
   else {
      argval.format = vpiBinStrVal;
      vpi_get_value(arg, &argval);
      if (vpi_chk_error(NULL)) {
         vpi_release_handle(arg);
         return;
      }

      if (strpbrk(argval.value.str, "xXzZ") != NULL)
         tb_printf(tb, "%d'b%s", (int)vpi_get(vpiSize, arg),
                   argval.value.str);
      else {
         argval.format = vpiDecStrVal;
         vpi_get_value(arg, &argval);
         tb_cat(tb, argval.value.str);
      }
   }

   format_padded(out, tb_get(tb), tb_len(tb), spec->width, spec);
   vpi_release_handle(arg);
}

static void interpret_format(ostream_t *out, const char *fmt, vpiHandle it)
{
   const char *start = fmt, *p = fmt;

   for (; *p; p++) {
      if (*p == '%') {
         if (start < p)
            ostream_write(out, start, p - start);

         p++;   // Skip over '%'

         format_spec_t spec = default_spec;

         if (*p == '-') {
            spec.left = true;
            p++;
         }

         if (*p == '0' && isdigit_iso88591(*(p + 1)))
            spec.pad = *p++;

         if (isdigit_iso88591(*p))
            spec.width = strtol(p, (char **)&p, 10);

         if (*p == '.') {
            p++;
            spec.precision = strtol(p, (char **)&p, 10);
         }

         const char conv = tolower_iso88591(*p);
         spec.upper = conv != *p;

         switch (conv) {
         case 's':
            format_string(out, it, &spec);
            break;
         case 'd':
         case 'b':
         case 'o':
         case 'x':
         case 'h':
         case 't':
         case 'e':
         case 'f':
         case 'g':
         case 'v':
         case 'u':
         case 'z':
            format_number(out, it, conv, &spec);
            break;
         case 'c':
            format_char(out, it, &spec);
            break;
         case 'm':
            {
               LOCAL_TEXT_BUF tb = tb_new();
               rt_scope_t *scope = vpi_calling_scope();
               if (scope != NULL)
                  vpi_format_scope(scope, tb);

               format_padded(out, tb_get(tb), tb_len(tb), spec.width, &spec);
            }
            break;
         case '%':
            ostream_putc(out, '%');
            break;
         case 'p':
            format_pattern(out, it, &spec);
            break;
         case '\0':
            ostream_putc(out, '%');
            jit_msg(NULL, DIAG_WARN, "missing format specifier after '%%'");
            return;
         default:
            jit_msg(NULL, DIAG_WARN, "unknown format specifier '%c'", *p);
         }

         start = p + 1;
      }
   }

   if (start < p)
      ostream_write(out, start, p - start);
}

static void verilog_printf(ostream_t *out, char default_radix, vpiHandle it)
{
   vpiHandle arg = vpi_scan(it);
   while (arg != NULL) {
      const bool is_null = vpi_get(vpiType, arg) == vpiOperation
         && vpi_get(vpiOpType, arg) == vpiNullOp;

      if (is_null)
         ostream_putc(out, ' ');
      else if (vpi_is_string(arg)) {
         s_vpi_value argval = { .format = vpiStringVal };
         vpi_get_value(arg, &argval);

         char *copy LOCAL = xstrdup(argval.value.str);
         interpret_format(out, copy, it);
      }
      else if (vpi_is_formatted(arg)) {
         s_vpi_value argval = { .format = vpiStringVal };
         vpi_get_value(arg, &argval);
         ostream_puts(out, argval.value.str);
      }
      else if (vpi_is_real(arg))
         format_real(out, arg, 'g', &default_spec);
      else
         format_radix(out, arg, default_radix, &default_spec);

      vpi_release_handle(arg);
      arg = vpi_scan(it);
   }
}

static PLI_INT32 display_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle it = vpi_iterate(vpiArgument, call);

   ostream_t *out = nvc_stdout();
   verilog_printf(out, *(char *)userdata, it);
   ostream_putc(out, '\n');
   return 0;
}

static PLI_INT32 write_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle it = vpi_iterate(vpiArgument, call);

   verilog_printf(nvc_stdout(), *(char *)userdata, it);
   return 0;
}

static void put_int_result(PLI_INT32 value)
{
   s_vpi_value result = {
      .format = vpiIntVal,
      .value = { .integer = value },
   };

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpi_put_value(call, &result, NULL, 0);
   vpi_release_handle(call);
}

static PLI_INT32 get_int_arg(vpiHandle arg)
{
   s_vpi_value value = { .format = vpiIntVal };
   vpi_get_value(arg, &value);
   return value.value.integer;
}

static void reset_time_format(void)
{
   free(time_format.suffix);
   time_format = (time_format_t){
      .units     = INT_MIN,
      .precision = 0,
      .suffix    = NULL,
      .min_width = 20,
   };
}

static PLI_INT32 timeformat_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle it = vpi_iterate(vpiArgument, call);
   vpi_release_handle(call);

   int nargs = 0;
   vpiHandle arg;
   for (; it != NULL && (arg = vpi_scan(it)) != NULL; nargs++) {
      switch (nargs) {
      case 0:
         {
            const PLI_INT32 units = get_int_arg(arg);
            if (units < -15 || units > 0)
               jit_msg(NULL, DIAG_WARN, "$timeformat units %d out of "
                       "range -15 to 0", units);
            else
               time_format.units = units;
         }
         break;
      case 1:
         {
            const PLI_INT32 precision = get_int_arg(arg);
            if (precision < 0 || precision > MAX_TIME_PRECISION)
               jit_msg(NULL, DIAG_WARN, "$timeformat precision %d out of "
                       "range 0 to %d", precision, MAX_TIME_PRECISION);
            else
               time_format.precision = precision;
         }
         break;
      case 2:
         {
            s_vpi_value value = { .format = vpiStringVal };
            vpi_get_value(arg, &value);

            if (!vpi_chk_error(NULL)) {
               free(time_format.suffix);
               time_format.suffix = xstrdup(value.value.str);
            }
         }
         break;
      case 3:
         time_format.min_width = get_int_arg(arg);
         break;
      }

      vpi_release_handle(arg);
   }

   if (nargs == 0)
      reset_time_format();

   return 0;
}

static void put_string(vpiHandle arg, const char *str)
{
   s_vpi_value value = {
      .format = vpiStringVal,
      .value = { .str = (PLI_BYTE8 *)str },
   };
   vpi_put_value(arg, &value, NULL, vpiNoDelay);
}

static void put_bytes(vpiHandle arg, const unsigned char *bytes, size_t len)
{
   // Unlike a string this may contain NUL characters

   LOCAL_TEXT_BUF tb = tb_new();
   for (size_t i = 0; i < len; i++)
      tb_printf(tb, "%02x", bytes[i]);

   s_vpi_value value = {
      .format = vpiHexStrVal,
      .value = { .str = (PLI_BYTE8 *)(len > 0 ? tb_get(tb) : "0") },
   };
   vpi_put_value(arg, &value, NULL, vpiNoDelay);
}

static char *get_string_arg(vpiHandle arg)
{
   s_vpi_value value = { .format = vpiStringVal };
   vpi_get_value(arg, &value);

   if (vpi_chk_error(NULL))
      return NULL;

   return xstrdup(value.value.str);
}

static vpiHandle iterate_args(void)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpi_release_handle(call);
   return argv;
}

static bool scan_args(vpiHandle *args, int count)
{
   // Get the first arguments of a task which takes a fixed number,
   // returns false if there are too few

   vpiHandle argv = iterate_args();

   int nargs = 0;
   for (int i = 0; i < count; i++) {
      if (argv != NULL && (args[i] = vpi_scan(argv)) != NULL)
         nargs++;
      else {
         args[i] = NULL;
         argv = NULL;
      }
   }

   if (argv != NULL)
      vpi_release_handle(argv);

   return nargs == count;
}

static void release_args(vpiHandle *args, int count)
{
   for (int i = 0; i < count; i++) {
      if (args[i] != NULL)
         vpi_release_handle(args[i]);
   }
}

static PLI_INT32 swrite_tf(PLI_BYTE8 *userdata)
{
   vpiHandle argv = iterate_args();
   vpiHandle dest = argv != NULL ? vpi_scan(argv) : NULL;
   if (dest != NULL) {
      LOCAL_TEXT_BUF tb = tb_new();
      ostream_t os = { .context = tb, .callback = tb_ostream_write };
      verilog_printf(&os, *(char *)userdata, argv);
      put_string(dest, tb_get(tb));
      vpi_release_handle(dest);
   }

   return 0;
}

static void sformat_args(text_buf_t *tb, vpiHandle argv)
{
   // The first argument is always the format even if it is a variable

   vpiHandle arg = argv != NULL ? vpi_scan(argv) : NULL;
   if (arg == NULL)
      return;

   ostream_t os = { .context = tb, .callback = tb_ostream_write };
   char *fmt LOCAL = get_string_arg(arg);
   if (fmt != NULL)
      interpret_format(&os, fmt, argv);

   vpi_release_handle(arg);

   int extra = 0;
   while ((arg = vpi_scan(argv)) != NULL) {
      vpi_release_handle(arg);
      extra++;
   }

   if (extra > 0)
      jit_msg(NULL, DIAG_WARN, "%d argument%s not used by the format string",
              extra, extra > 1 ? "s" : "");
}

static PLI_INT32 sformat_tf(PLI_BYTE8 *userdata)
{
   vpiHandle argv = iterate_args();
   vpiHandle dest = argv != NULL ? vpi_scan(argv) : NULL;
   if (dest != NULL) {
      LOCAL_TEXT_BUF tb = tb_new();
      sformat_args(tb, argv);
      put_string(dest, tb_get(tb));
      vpi_release_handle(dest);
   }

   return 0;
}

static PLI_INT32 sformatf_size(PLI_BYTE8 *userdata)
{
   // Used when the result is an operand of an operator for vectors
   return MAX_FORMAT_CHARS * 8;
}

static PLI_INT32 sformatf_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   vpiHandle argv = vpi_iterate(vpiArgument, call);

   // The parser adds the length of the time unit as the first argument
   vpiHandle unit = vpi_scan(argv);
   vpi_release_handle(unit);

   LOCAL_TEXT_BUF tb = tb_new();
   sformat_args(tb, argv);

   put_string(call, tb_get(tb));
   vpi_release_handle(call);
   return 0;
}

static open_file_t *find_file(uint32_t fd)
{
   const uint32_t index = fd & ~FD_FLAG;
   if (!(fd & FD_FLAG) || index >= num_fds || fd_files[index].file == NULL)
      return NULL;

   return &(fd_files[index]);
}

static void invalid_file(uint32_t fd)
{
   // The simulation continues as in a test which does not check the result
   // of $fopen

   jit_msg(NULL, DIAG_WARN, "invalid file descriptor %d", (int)fd);
   last_error = EBADF;
}

static FILE *get_file_stream(vpiHandle arg)
{
   // Get a file that can be read or positioned, or NULL with a warning

   const uint32_t fd = get_int_arg(arg);
   if (fd == FD_STDIN)
      return stdin;

   open_file_t *of = find_file(fd);
   if (of == NULL) {
      invalid_file(fd);
      return NULL;
   }

   of->error = 0;

   if (of->writing) {
      // Required by C between a write and a read
      fseek(of->file, 0, SEEK_CUR);
      of->writing = false;
   }

   return of->file;
}

static void write_stderr(const char *buf, size_t len)
{
   // Often redirected to the same file as the standard output
   fflush(stdout);
   fwrite(buf, 1, len, stderr);
   fflush(stderr);
}

static uint32_t write_file(uint32_t fd, const char *buf, size_t len)
{
   // Returns the descriptor for the rest of the same text, without what is
   // not open so that there is one warning only

   if (fd & FD_FLAG) {
      if (fd == FD_STDOUT)
         ostream_write(nvc_stdout(), buf, len);
      else if (fd == FD_STDERR)
         write_stderr(buf, len);
      else {
         open_file_t *of = find_file(fd);
         if (of == NULL) {
            invalid_file(fd);
            return 0;
         }

         of->error = 0;

         if (!of->writing) {
            fseek(of->file, 0, SEEK_CUR);
            of->writing = true;
         }

         fwrite(buf, 1, len, of->file);
      }

      return fd;
   }

   uint32_t others = 0;
   if (fd & MCD_STDOUT)
      ostream_write(nvc_stdout(), buf, len);

   if ((fd & MCD_STDERR) && mcd_files[1] == NULL) {
      write_stderr(buf, len);
      fd &= ~MCD_STDERR;
      others = MCD_STDERR;
   }

   uint32_t closed = 0;
   for (int i = MCD_FIRST; i < MCD_BITS; i++) {
      if (!(fd & (UINT32_C(1) << i)))
         continue;
      else if (mcd_files[i] == NULL)
         closed |= UINT32_C(1) << i;
      else
         fwrite(buf, 1, len, mcd_files[i]);
   }

   if (closed != 0)
      invalid_file(fd);

   return (fd & ~closed) | others;
}

static void file_ostream_write(const char *buf, size_t len, void *ctx)
{
   uint32_t *fd = ctx;
   *fd = write_file(*fd, buf, len);
}

static uint32_t open_file(const char *name, const char *mode)
{
   // Without a mode the result is a multichannel descriptor
   char osmode[4] = "wb";
   if (mode != NULL)
      checked_sprintf(osmode, sizeof(osmode), "%c%sb", mode[0],
                      strchr(mode, '+') ? "+" : "");

#ifdef __MINGW32__
   FILE *f = _fsopen(name, osmode, _SH_DENYNO);
#else
   FILE *f = fopen(name, osmode);
#endif

   if (f == NULL) {
      last_error = errno;
      return 0;
   }

   if (mode == NULL) {
      // The bit of the standard error is used last
      for (int i = MCD_FIRST; i < MCD_BITS; i++) {
         const int bit = i + 1 < MCD_BITS ? i + 1 : MCD_FIRST;
         if (mcd_files[bit] == NULL) {
            mcd_files[bit] = f;
            return UINT32_C(1) << bit;
         }
      }

      fclose(f);
      last_error = EMFILE;
      return 0;
   }

   unsigned index = 3;   // After the standard files
   for (; index < num_fds && fd_files[index].file != NULL; index++);

   if (index >= num_fds) {
      const unsigned count = MAX(16, num_fds * 2);
      fd_files = xrealloc_array(fd_files, count, sizeof(open_file_t));
      memset(fd_files + num_fds, '\0',
             (count - num_fds) * sizeof(open_file_t));
      num_fds = count;
   }

   fd_files[index] = (open_file_t){ .file = f, .writing = mode[0] != 'r' };
   return FD_FLAG | index;
}

static bool close_file(uint32_t fd)
{
   if (fd & FD_FLAG) {
      open_file_t *of = find_file(fd);
      if (of == NULL)
         return (fd & ~FD_FLAG) < 3;

      fclose(of->file);
      of->file = NULL;
      return true;
   }

   for (int i = MCD_FIRST; i < MCD_BITS; i++) {
      if (!(fd & (UINT32_C(1) << i)))
         continue;
      else if (mcd_files[i] == NULL) {
         if (i == MCD_FIRST)
            continue;   // The standard error

         return false;
      }

      fclose(mcd_files[i]);
      mcd_files[i] = NULL;
   }

   return true;
}

static PLI_INT32 fopen_tf(PLI_BYTE8 *userdata)
{
   vpiHandle args[2];
   scan_args(args, 2);

   char *file_name LOCAL = args[0] != NULL ? get_string_arg(args[0]) : NULL;
   char *mode LOCAL = args[1] != NULL ? get_string_arg(args[1]) : NULL;

   release_args(args, 2);

   if (mode != NULL && mode[0] != 'r' && mode[0] != 'w' && mode[0] != 'a')
      jit_msg(NULL, DIAG_FATAL, "invalid file mode \"%s\"", mode);

   if (file_name == NULL || *file_name == '\0')
      put_int_result(0);
   else
      put_int_result(open_file(file_name, mode));

   return 0;
}

static PLI_INT32 fclose_tf(PLI_BYTE8 *userdata)
{
   vpiHandle fd_arg;
   if (scan_args(&fd_arg, 1)) {
      const PLI_INT32 fd = get_int_arg(fd_arg);
      vpi_close_monitors(fd);
      if (!close_file(fd)) {
         jit_msg(NULL, DIAG_WARN, "$fclose called with invalid file "
                 "descriptor %d", fd);
         last_error = EBADF;
      }
      vpi_release_handle(fd_arg);
   }

   return 0;
}

static PLI_INT32 fflush_tf(PLI_BYTE8 *userdata)
{
   // There is no need to find the files in a multichannel descriptor as
   // it does no harm to flush the others
   fflush(NULL);
   return 0;
}

static PLI_INT32 feof_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = 1;
   vpiHandle fd_arg;
   if (scan_args(&fd_arg, 1)) {
      FILE *f = get_file_stream(fd_arg);
      result = f == NULL || feof(f);
      vpi_release_handle(fd_arg);
   }

   put_int_result(result);
   return 0;
}

static PLI_INT32 ferror_tf(PLI_BYTE8 *userdata)
{
   vpiHandle args[2];
   scan_args(args, 2);

   int error = last_error;
   const uint32_t fd = args[0] != NULL ? get_int_arg(args[0]) : 0;
   if (fd != 0) {
      // Any error in opening a file is reported for descriptor zero
      open_file_t *of = find_file(fd);
      if (of != NULL)
         error = of->error ?: (ferror(of->file) ? EIO : 0);
      else if (!(fd & FD_FLAG) || (fd & ~FD_FLAG) >= 3)
         error = EBADF;
      else
         error = 0;
   }

   if (args[1] != NULL)
      put_string(args[1], error != 0 ? strerror(error) : "");

   release_args(args, 2);
   put_int_result(error);
   return 0;
}

static PLI_INT32 seek_file(vpiHandle arg, long offset, int whence)
{
   FILE *f = get_file_stream(arg);
   if (f == NULL)
      return -1;

   errno = EINVAL;
   if (whence >= 0 && fseek(f, offset, whence) == 0)
      return 0;

   open_file_t *of = find_file(get_int_arg(arg));
   if (of != NULL)
      of->error = errno;

   return -1;
}

static PLI_INT32 fseek_tf(PLI_BYTE8 *userdata)
{
   vpiHandle args[3];
   PLI_INT32 result = -1;
   if (scan_args(args, 3)) {
      static const int whence[] = { SEEK_SET, SEEK_CUR, SEEK_END };
      const PLI_INT32 op = get_int_arg(args[2]);
      const bool valid = op >= 0 && op < ARRAY_LEN(whence);
      result = seek_file(args[0], get_int_arg(args[1]), valid ? whence[op] : -1);
   }

   release_args(args, 3);
   put_int_result(result);
   return 0;
}

static PLI_INT32 rewind_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = -1;
   vpiHandle fd_arg;
   if (scan_args(&fd_arg, 1)) {
      result = seek_file(fd_arg, 0, SEEK_SET);
      vpi_release_handle(fd_arg);
   }

   put_int_result(result);
   return 0;
}

static PLI_INT32 ftell_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = -1;
   vpiHandle fd_arg;
   if (scan_args(&fd_arg, 1)) {
      FILE *f = get_file_stream(fd_arg);
      result = f != NULL ? ftell(f) : -1;
      vpi_release_handle(fd_arg);
   }

   put_int_result(result);
   return 0;
}

static PLI_INT32 fgetc_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = EOF;
   vpiHandle fd_arg;
   if (scan_args(&fd_arg, 1)) {
      FILE *f = get_file_stream(fd_arg);
      result = f != NULL ? fgetc(f) : EOF;
      vpi_release_handle(fd_arg);
   }

   put_int_result(result);
   return 0;
}

static PLI_INT32 ungetc_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = EOF;
   vpiHandle args[2];
   if (scan_args(args, 2)) {
      const PLI_INT32 ch = get_int_arg(args[0]);
      FILE *f = get_file_stream(args[1]);
      if (f != NULL && ungetc(ch, f) != EOF)
         result = 0;
   }

   release_args(args, 2);
   put_int_result(result);
   return 0;
}

static PLI_INT32 fdisplay_tf(PLI_BYTE8 *userdata)
{
   const char *fmt = (const char *)userdata;
   const bool newline = fmt[1] == 'n';

   vpiHandle argv = iterate_args();
   vpiHandle fd_arg = argv != NULL ? vpi_scan(argv) : NULL;
   if (fd_arg != NULL) {
      uint32_t fd = get_int_arg(fd_arg);
      ostream_t os = {
         .context = &fd,
         .callback = file_ostream_write,
      };
      verilog_printf(&os, fmt[0], argv);
      if (newline)
         ostream_putc(&os, '\n');
      vpi_release_handle(fd_arg);
   }

   return 0;
}

static size_t read_word(FILE *f, unsigned width, uint64_t *abits,
                        uint64_t *bbits)
{
   // The first byte is the most significant, the bits after the end of
   // the file do not change

   const int nbytes = (width + 7) / 8;
   size_t nread = 0;
   for (int i = nbytes - 1; i >= 0; i--, nread++) {
      const int ch = fgetc(f);
      if (ch == EOF)
         break;

      const uint64_t mask = UINT64_C(0xff) << (i % 8 * 8);
      abits[i / 8] &= ~mask;
      abits[i / 8] |= (uint64_t)ch << (i % 8 * 8);
      bbits[i / 8] &= ~mask;
   }

   return nread;
}

static PLI_INT32 fread_memory(FILE *f, vpi_memory_t *mem, vpiHandle argv)
{
   int64_t start = mem->low, count = INT64_MAX;

   vpiHandle arg = vpi_scan(argv);
   if (arg != NULL) {
      const bool is_null = vpi_get(vpiType, arg) == vpiOperation
         && vpi_get(vpiOpType, arg) == vpiNullOp;
      if (!is_null)
         start = get_int_arg(arg);
      vpi_release_handle(arg);

      if ((arg = vpi_scan(argv)) != NULL) {
         count = get_int_arg(arg);
         vpi_release_handle(arg);
      }
   }

   if (start < mem->low || start > mem->high) {
      jit_msg(NULL, DIAG_WARN, "$fread address %"PRIi64" is outside the "
              "range of the memory [%"PRIi64":%"PRIi64"]", start,
              mem->low, mem->high);
      return 0;
   }

   const int nwords = (mem->width + 63) / 64;
   uint64_t *bits LOCAL = xmalloc_array(nwords * 2, sizeof(uint64_t));

   PLI_INT32 result = 0;
   for (int64_t addr = start; addr <= mem->high && count > 0;
        addr++, count--) {
      for (int i = 0; i < mem->per_addr; i++) {
         vpi_get_word(mem, addr, i, bits, bits + nwords);

         const size_t nread =
            read_word(f, mem->width, bits, bits + nwords);
         if (nread == 0)
            return result;

         vpi_put_word(mem, addr, i, bits, bits + nwords);
         result += nread;
      }
   }

   return result;
}

static PLI_INT32 fread_tf(PLI_BYTE8 *userdata)
{
   vpiHandle argv = iterate_args();
   vpiHandle dest = argv != NULL ? vpi_scan(argv) : NULL;
   vpiHandle fd_arg = dest != NULL ? vpi_scan(argv) : NULL;
   if (fd_arg == NULL)
      jit_msg(NULL, DIAG_FATAL, "missing argument for $fread");

   FILE *f = get_file_stream(fd_arg);
   vpi_release_handle(fd_arg);

   if (f == NULL) {
      vpi_release_handle(dest);
      vpi_release_handle(argv);
      put_int_result(0);
      return 0;
   }

   PLI_INT32 result = 0;
   vpi_memory_t mem;
   if (vpi_open_memory(dest, &mem)) {
      result = fread_memory(f, &mem, argv);
      vpi_close_memory(&mem, true);
   }
   else {
      const PLI_INT32 size = vpi_get(vpiSize, dest);
      if (size <= 0)
         jit_msg(NULL, DIAG_FATAL, "cannot read into this argument "
                 "of $fread");

      const int nwords = (size + 63) / 64;
      uint64_t *bits LOCAL = xcalloc_array(nwords * 2, sizeof(uint64_t));

      s_vpi_value value = { .format = vpiVectorVal };
      vpi_get_value(dest, &value);
      if (!vpi_chk_error(NULL))
         vpi_parse_number(&value, size, bits, bits + nwords);

      result = read_word(f, size, bits, bits + nwords);

      if (result > 0) {
         s_vpi_vecval *vec LOCAL =
            xcalloc_array(nwords * 2, sizeof(s_vpi_vecval));
         for (int i = 0; i < nwords * 2; i++) {
            vec[i].aval = bits[i / 2] >> (i % 2 * 32);
            vec[i].bval = bits[nwords + i / 2] >> (i % 2 * 32);
         }

         value = (s_vpi_value){
            .format = vpiVectorVal,
            .value = { .vector = vec },
         };
         vpi_put_value(dest, &value, NULL, vpiNoDelay);
      }
   }

   vpi_release_handle(dest);
   vpi_release_handle(argv);
   put_int_result(result);
   return 0;
}

static int scan_getc(scan_src_t *src)
{
   int ch;
   if (src->file != NULL)
      ch = fgetc(src->file);
   else
      ch = src->str[src->pos] ? (unsigned char)src->str[src->pos++] : EOF;

   if (ch == EOF)
      src->eof = true;

   return ch;
}

static void scan_ungetc(scan_src_t *src, int ch)
{
   if (ch == EOF)
      return;

   src->eof = false;
   if (src->file != NULL)
      ungetc(ch, src->file);
   else
      src->pos--;
}

static void scan_skip_ws(scan_src_t *src)
{
   int ch;
   while ((ch = scan_getc(src)) != EOF) {
      if (!isspace_iso88591(ch)) {
         scan_ungetc(src, ch);
         break;
      }
   }
}

static bool scan_number(scan_src_t *src, bool real, int width, text_buf_t *tb)
{
   // Optional sign and decimal digits, or a single X or Z digit, or a real
   // number, see 1800-2023 section 21.3.4.3

   scan_skip_ws(src);

   enum { SIGN, DIGITS, FRACTION, EXP_SIGN, EXPONENT } state = SIGN;
   bool any = false;

   while (width-- > 0) {
      const int ch = scan_getc(src);
      if (ch == EOF)
         break;
      else if ((ch == '+' || ch == '-')
               && (state == SIGN || state == EXP_SIGN)) {
         tb_append(tb, ch);
         state++;
         continue;
      }
      else if (isdigit_iso88591(ch)) {
         if (state == SIGN || state == EXP_SIGN)
            state++;
         any = true;
      }
      else if (!real && any && ch == '_')
         ;
      else if (!real && !any && strchr("xXzZ?", ch) != NULL) {
         tb_append(tb, ch);
         return true;
      }
      else if (real && ch == '.' && state <= DIGITS)
         state = FRACTION;
      else if (real && any && toupper_iso88591(ch) == 'E'
               && (state == DIGITS || state == FRACTION))
         state = EXP_SIGN;
      else {
         scan_ungetc(src, ch);
         break;
      }

      tb_append(tb, ch);
   }

   return any;
}

static bool scan_token(scan_src_t *src, const char *accept, int width,
                       text_buf_t *tb)
{
   // Read characters from the set or any except spaces if it is NULL

   scan_skip_ws(src);

   int ch;
   while (width-- > 0 && (ch = scan_getc(src)) != EOF) {
      if (accept == NULL ? isspace_iso88591(ch) : strchr(accept, ch) == NULL) {
         scan_ungetc(src, ch);
         break;
      }

      tb_append(tb, ch);
   }

   return tb_len(tb) > 0;
}

static bool scan_assign(vpiHandle arg, char conv, const char *tok)
{
   s_vpi_value value = { .value = { .str = (PLI_BYTE8 *)tok } };

   switch (conv) {
   case 'd': value.format = vpiDecStrVal; break;
   case 'b': value.format = vpiBinStrVal; break;
   case 'o': value.format = vpiOctStrVal; break;
   case 'h': value.format = vpiHexStrVal; break;
   case 's': value.format = vpiStringVal; break;
   case 'c':
      value.format = vpiIntVal;
      value.value.integer = (unsigned char)tok[0];
      break;
   case 'f':
      {
         char *end;
         value.format = vpiRealVal;
         value.value.real = strtod(tok, &end);
         if (end == tok)
            return false;
      }
      break;
   }

   vpi_put_value(arg, &value, NULL, vpiNoDelay);
   return !vpi_chk_error(NULL);
}

static void scan_time(text_buf_t *tb)
{
   // Convert from the units of $timeformat to those of the calling module
   // and round, see 1800-2023 section 21.3.4.3

   int64_t unit, precision;
   vpi_scope_timescale(vpi_calling_scope(), &unit, &precision);

   char *end;
   double value = strtod(tb_get(tb), &end);
   if (unit == 0 || end == tb_get(tb))
      return;

   const int units = time_format.units != INT_MIN
      ? time_format.units : vpi_get(vpiTimePrecision, NULL);
   const int64_t scale = time_pow10(units + 15);

   const double digits = pow(10.0, time_format.precision);
   if (fabs(value * digits) < 0x1p53)
      value = round(value * digits) / digits;

   if (scale >= unit)
      value *= scale / unit;
   else
      value /= unit / scale;

   tb_rewind(tb);
   tb_printf(tb, "%.17g", value);
}

static bool scan_binary(scan_src_t *src, vpiHandle arg, char conv, int width)
{
   // Unformatted words of 32 bits as written by '%u' or '%z', the width is
   // a number of bits

   if (arg != NULL && vpi_is_real(arg)) {
      jit_msg(NULL, DIAG_WARN, "argument of format specifier '%%%c' cannot be "
              "a real number", conv);
      return false;
   }

   const int size = arg == NULL ? 32 : vpi_get(vpiSize, arg);
   const int nbits = width == INT_MAX ? size : MAX(width, 1);
   const int nwords = (size + 31) / 32;
   const int nbytes = conv == 'z' ? sizeof(s_vpi_vecval) : sizeof(PLI_UINT32);
   s_vpi_vecval *vec LOCAL = xcalloc_array(nwords, sizeof(s_vpi_vecval));

   for (int i = 0; i < nbits; i += 32) {
      s_vpi_vecval word = {};
      unsigned char *bytes = (unsigned char *)&word;
      for (int j = 0; j < nbytes; j++) {
         const int ch = scan_getc(src);
         if (ch == EOF)
            return false;

         bytes[j] = ch;
      }

      if (nbits - i < 32) {
         const PLI_UINT32 mask = (UINT32_C(1) << (nbits - i)) - 1;
         word.aval &= mask;
         word.bval &= mask;
      }

      if (i / 32 < nwords)
         vec[i / 32] = word;
   }

   if (arg != NULL) {
      s_vpi_value value = {
         .format = vpiVectorVal,
         .value = { .vector = vec },
      };
      vpi_put_value(arg, &value, NULL, vpiNoDelay);
   }

   return true;
}

static PLI_INT32 scan_format(scan_src_t *src, const char *fmt, vpiHandle argv)
{
   LOCAL_TEXT_BUF tb = tb_new();
   int assigned = 0;
   bool converted = false;

   for (const char *p = fmt; *p; p++) {
      if (isspace_iso88591(*p)) {
         scan_skip_ws(src);
         continue;
      }

      if (*p != '%' || p[1] == '%') {
         if (*p == '%') {
            scan_skip_ws(src);
            p++;
         }

         const int ch = scan_getc(src);
         if (ch != (unsigned char)*p) {
            scan_ungetc(src, ch);
            break;
         }
         continue;
      }

      const bool suppress = *++p == '*';
      if (suppress)
         p++;

      int width = 0;
      for (; isdigit_iso88591(*p); p++)
         width = MIN(width * 10 + *p - '0', INT_MAX / 20);

      if (width == 0)
         width = INT_MAX;

      tb_rewind(tb);

      char conv = tolower_iso88591(*p);
      if (conv == 'u' || conv == 'z') {
         vpiHandle arg =
            argv != NULL && !suppress ? vpi_scan(argv) : NULL;
         const bool ok = scan_binary(src, arg, conv, width);

         if (arg != NULL)
            vpi_release_handle(arg);
         else if (!suppress)
            return assigned;

         if (!ok)
            break;

         converted = true;
         assigned += !suppress;
         continue;
      }

      bool ok = false;
      switch (conv) {
      case 'c':
         {
            const int ch = scan_getc(src);
            if (ch != EOF) {
               tb_append(tb, ch);
               ok = true;
            }
         }
         break;
      case 'd':
         ok = scan_number(src, false, width, tb);
         break;
      case 'b':
         ok = scan_token(src, "01_xXzZ?", width, tb);
         break;
      case 'o':
         ok = scan_token(src, "01234567_xXzZ?", width, tb);
         break;
      case 'x':
         conv = 'h';
         // Fall-through
      case 'h':
         ok = scan_token(src, "0123456789abcdefABCDEF_xXzZ?", width, tb);
         break;
      case 'e':
      case 'f':
      case 'g':
         conv = 'f';
         ok = scan_number(src, true, width, tb);
         break;
      case 't':
         conv = 'f';
         if ((ok = scan_number(src, true, width, tb)))
            scan_time(tb);
         break;
      case 'm':
         {
            // Does not read anything
            rt_scope_t *scope = vpi_calling_scope();
            if (scope != NULL)
               vpi_format_scope(scope, tb);

            conv = 's';
            ok = true;
         }
         break;
      case 's':
         ok = scan_token(src, NULL, width, tb);
         break;
      default:
         if (*p == '\0')
            jit_msg(NULL, DIAG_WARN, "missing scanf format specifier");
         else
            jit_msg(NULL, DIAG_WARN, "unknown scanf format specifier '%c'",
                    *p);
         goto out;
      }

      if (!ok)
         break;

      converted = true;

      if (suppress)
         continue;

      vpiHandle arg = argv != NULL ? vpi_scan(argv) : NULL;
      if (arg == NULL)
         return assigned;

      ok = scan_assign(arg, conv, tb_get(tb));
      vpi_release_handle(arg);

      if (!ok)
         break;

      assigned++;
   }

   if (!converted && src->eof)
      assigned = -1;

 out:
   if (argv != NULL)
      vpi_release_handle(argv);

   return assigned;
}

static PLI_INT32 fscanf_tf(PLI_BYTE8 *userdata)
{
   const bool is_file = userdata != NULL;

   vpiHandle argv = iterate_args();
   vpiHandle src_arg = argv != NULL ? vpi_scan(argv) : NULL;
   vpiHandle fmt_arg = src_arg != NULL ? vpi_scan(argv) : NULL;

   PLI_INT32 result = -1;
   if (fmt_arg != NULL) {
      char *fmt LOCAL = get_string_arg(fmt_arg);
      char *str LOCAL = NULL;
      scan_src_t src = {};
      if (is_file)
         src.file = get_file_stream(src_arg);
      else
         src.str = str = get_string_arg(src_arg);

      if (fmt != NULL && (src.file != NULL || src.str != NULL))
         result = scan_format(&src, fmt, argv);

      vpi_release_handle(fmt_arg);
   }

   if (src_arg != NULL)
      vpi_release_handle(src_arg);

   put_int_result(result);
   return 0;
}

static PLI_INT32 fgets_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = 0;
   vpiHandle args[2];
   if (scan_args(args, 2)) {
      FILE *f = get_file_stream(args[1]);

      // Characters which do not fit are left for the next call
      PLI_INT32 limit = vpi_get(vpiSize, args[0]) / 8;
      if (vpi_is_formatted(args[0]))
         limit = INT32_MAX;   // The size of a string can change

      LOCAL_TEXT_BUF tb = tb_new();
      int ch = 0;
      while (f != NULL && result < limit && ch != '\n'
             && (ch = fgetc(f)) != EOF) {
         tb_append(tb, ch);
         result++;
      }

      if (result > 0)
         put_bytes(args[0], (const unsigned char *)tb_get(tb), result);
   }

   release_args(args, 2);
   put_int_result(result);
   return 0;
}

static PLI_INT32 test_plusargs_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = 0;
   vpiHandle arg;
   if (scan_args(&arg, 1)) {
      char *str LOCAL = get_string_arg(arg);
      if (str != NULL && vpi_find_plusarg(str, strlen(str)) != NULL)
         result = 1;
      vpi_release_handle(arg);
   }

   put_int_result(result);
   return 0;
}

static PLI_INT32 system_tf(PLI_BYTE8 *userdata)
{
   // See 1800-2017 section 20.18.1

   PLI_INT32 result;
   vpiHandle arg;
   if (scan_args(&arg, 1)) {
      char *str LOCAL = get_string_arg(arg);

      // Keep the output of the command in order with that of the model
      fflush(NULL);

      result = system(str ?: "");
      vpi_release_handle(arg);
   }
   else
      result = system(NULL);

   if (userdata == NULL)
      put_int_result(result);

   return 0;
}

static void assign_plusarg(vpiHandle var, char conv, const char *str)
{
   if (conv != 's' && *str == '\0')
      str = "0";

   char *end = NULL;
   if (conv == 'f')
      strtod(str, &end);

   if (str[strspn(str, "_")] == '\0' && conv != 's')
      ;   // There are no digits
   else if (end != NULL && *end != '\0')
      ;   // Not a real number
   else if (scan_assign(var, conv, str))
      return;

   // See 1800-2023 section 21.6
   jit_msg(NULL, DIAG_WARN, "invalid value %s for $value$plusargs", str);

   LOCAL_TEXT_BUF tb = tb_new();
   for (int i = vpi_get(vpiSize, var); i > 0; i--)
      tb_append(tb, 'x');

   scan_assign(var, 'b', tb_get(tb));
}

static PLI_INT32 value_plusargs_tf(PLI_BYTE8 *userdata)
{
   PLI_INT32 result = 0;
   vpiHandle args[2];
   if (scan_args(args, 2)) {
      char *str LOCAL = get_string_arg(args[0]);
      const char *fmt = str != NULL ? strchr(str, '%') : NULL;
      const char *p = fmt;
      if (p != NULL)
         for (p++; isdigit_iso88591(*p); p++);

      char conv = p != NULL ? tolower_iso88591(*p) : '\0';
      switch (conv) {
      case 'd':
      case 'o':
      case 'h':
      case 'b':
      case 's':
         break;
      case 'x':
         conv = 'h';
         break;
      case 'e':
      case 'f':
      case 'g':
         conv = 'f';
         break;
      default:
         jit_msg(NULL, DIAG_WARN, "invalid format \"%s\" for $value$plusargs",
                 str ?: "");
         fmt = NULL;
         break;
      }

      const char *value =
         fmt != NULL ? vpi_find_plusarg(str, fmt - str) : NULL;
      if (value != NULL) {
         assign_plusarg(args[1], conv, value);
         result = 1;
      }
   }

   release_args(args, 2);
   put_int_result(result);
   return 0;
}

static void format_time_scale(text_buf_t *tb, int64_t scale)
{
   static const char *units[] = { "fs", "ps", "ns", "us", "ms", "s" };

   int pos = 0;
   for (; scale >= 1000 && pos + 1 < ARRAY_LEN(units); scale /= 1000, pos++);

   if (scale == 0)
      tb_cat(tb, "unknown");
   else
      tb_printf(tb, "%d%s", (int)scale, units[pos]);
}

static PLI_INT32 printtimescale_tf(PLI_BYTE8 *userdata)
{
   rt_scope_t *s = vpi_calling_scope();

   LOCAL_TEXT_BUF tb = tb_new();
   tb_cat(tb, "Time scale of (");

   // The parser replaces the name by a string and adds that of the package
   // or compilation unit
   vpiHandle arg;
   char *path LOCAL = NULL;
   if (scan_args(&arg, 1)) {
      path = get_string_arg(arg);
      vpi_release_handle(arg);
   }

   if (path != NULL && strstr(path, "::") != NULL) {
      tb_cat(tb, path);
      s = NULL;
   }
   else if (path != NULL && (s = vpi_find_name(path, NULL)) == NULL) {
      jit_msg(NULL, DIAG_WARN, "cannot find %s for $printtimescale", path);
      return 0;
   }
   else if (s == NULL)
      return 0;
   else
      vpi_format_scope(s, tb);

   int64_t unit, precision;
   vpi_scope_timescale(s, &unit, &precision);

   tb_cat(tb, ") is ");
   format_time_scale(tb, unit);
   tb_cat(tb, " / ");
   format_time_scale(tb, precision ?: unit);
   tb_append(tb, '\n');

   ostream_puts(nvc_stdout(), tb_get(tb));
   return 0;
}

static PLI_INT32 dumpfile_tf(PLI_BYTE8 *userdata)
{
   vpiHandle arg;
   if (scan_args(&arg, 1)) {
      char *name LOCAL = get_string_arg(arg);
      if (name != NULL && *name != '\0')
         vpi_dump_file(name);
      vpi_release_handle(arg);
   }

   return 0;
}

static PLI_INT32 dumpvars_tf(PLI_BYTE8 *userdata)
{
   vpiHandle argv = iterate_args();
   vpiHandle arg = argv != NULL ? vpi_scan(argv) : NULL;
   if (arg == NULL) {
      vpi_dump_vars(0, NULL);
      return 0;
   }

   const int levels = get_int_arg(arg);
   vpi_release_handle(arg);

   // The parser replaces names by strings
   int names = 0;
   for (; (arg = vpi_scan(argv)) != NULL; names++) {
      char *path LOCAL = get_string_arg(arg);
      if (path != NULL)
         vpi_dump_vars(levels, path);
      vpi_release_handle(arg);
   }

   if (names == 0)
      vpi_dump_vars(levels, NULL);

   return 0;
}

static int mtm_column(const char *str, const char *prefix)
{
   const size_t len = strlen(prefix);
   if (strncmp(str, prefix, len) != 0)
      return -1;
   else if (strcmp(str + len, "MINIMUM") == 0)
      return 0;
   else if (strcmp(str + len, "TYPICAL") == 0)
      return 1;
   else if (strcmp(str + len, "MAXIMUM") == 0)
      return 2;
   else
      return -1;
}

static PLI_INT32 sdf_annotate_tf(PLI_BYTE8 *userdata)
{
   // See 1800-2023 section 32.9

   enum { FILE_NAME, SCOPE, CONFIG, LOG, MTM, FACTORS, TYPE, MAX_ARGS };
   char *args[MAX_ARGS] = {};

   int nargs = 0;
   vpiHandle argv = iterate_args(), arg;
   while (argv != NULL && (arg = vpi_scan(argv)) != NULL) {
      if (nargs < MAX_ARGS)
         args[nargs++] = get_string_arg(arg);
      vpi_release_handle(arg);
   }

   for (int i = 0; i < nargs; i++) {
      if (args[i] != NULL && args[i][0] == '\0') {
         free(args[i]);
         args[i] = NULL;
      }
   }

   if (args[FILE_NAME] == NULL) {
      jit_msg(NULL, DIAG_ERROR, "missing file name for $sdf_annotate");
      goto cleanup;
   }

   rt_scope_t *s = vpi_calling_scope();
   if (args[SCOPE] != NULL && (s = vpi_find_name(args[SCOPE], NULL)) == NULL) {
      jit_msg(NULL, DIAG_ERROR, "cannot find instance %s for $sdf_annotate",
              args[SCOPE]);
      goto cleanup;
   }

   // Without an instance the scope is the module with the call
   vlog_node_t body;
   while (s != NULL && s->parent != NULL && args[SCOPE] == NULL
          && ((body = vlog_block_body(s->where)) == NULL
              || vlog_kind(body) != V_INST_BODY))
      s = s->parent;

   if (args[CONFIG] != NULL)
      jit_msg(NULL, DIAG_WARN, "the configuration file of $sdf_annotate is "
              "not supported and is ignored");

   static const int columns[] = {
      [DELAYS_TYP] = 1, [DELAYS_MIN] = 0, [DELAYS_MAX] = 2
   };

   int column = columns[opt_get_int(OPT_DELAYS)];
   if (args[MTM] != NULL && strcmp(args[MTM], "TOOL_CONTROL") != 0
       && (column = mtm_column(args[MTM], "")) < 0) {
      jit_msg(NULL, DIAG_ERROR, "invalid mtm_spec argument \"%s\" for "
              "$sdf_annotate", args[MTM]);
      goto cleanup;
   }

   double factors[3] = { 1.0, 1.0, 1.0 };
   if (args[FACTORS] != NULL
       && sscanf(args[FACTORS], "%lf:%lf:%lf", &factors[0], &factors[1],
                 &factors[2]) != 3) {
      jit_msg(NULL, DIAG_ERROR, "invalid scale_factors argument \"%s\" for "
              "$sdf_annotate", args[FACTORS]);
      goto cleanup;
   }

   const double scale = factors[column];

   if (args[TYPE] != NULL && strcmp(args[TYPE], "FROM_MTM") != 0
       && (column = mtm_column(args[TYPE], "FROM_")) < 0) {
      jit_msg(NULL, DIAG_ERROR, "invalid scale_type argument \"%s\" for "
              "$sdf_annotate", args[TYPE]);
      goto cleanup;
   }

   if (s != NULL)
      sdf_annotate(get_model(), s, args[FILE_NAME], column, scale);

 cleanup:
   for (int i = 0; i < nargs; i++)
      free(args[i]);

   return 0;
}

static PLI_INT32 dumpctrl_tf(PLI_BYTE8 *userdata)
{
   switch (*userdata) {
   case '0': vpi_dump_enable(false); break;
   case '1': vpi_dump_enable(true); break;
   case 'a': vpi_dump_all(); break;
   case 'f': vpi_dump_flush(); break;
   case 'l':
      {
         vpiHandle arg;
         if (scan_args(&arg, 1)) {
            vpi_dump_limit(get_int_arg(arg));
            vpi_release_handle(arg);
         }
      }
      break;
   }

   return 0;
}

static PLI_INT32 finish_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle status = vpi_scan(argv);

   if (status != NULL) {
      // Only selects the information to print
      vpi_release_handle(argv);
      vpi_release_handle(status);
   }

   notef("$finish called");

   if (!model_finish_reset(get_model_or_null()))
      jit_abort();

   return 0;
}

static PLI_INT32 stop_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   // The optional argument selects the diagnostic messages printed and
   // does not change what happens
   vpi_release_handle(call);

   notef("$stop called");

   if (!model_pause(get_model()))
      jit_abort();

   return 0;
}

static PLI_INT32 diag_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);

   LOCAL_TEXT_BUF tb = tb_new();

   ostream_t os = {
      .callback = tb_ostream_write,
      .context = tb,
      .charset = CHARSET_ISO88591,
   };

   verilog_printf(&os, 'd', argv);

   diag_t *d = diag_new((uintptr_t)userdata, NULL);
   diag_write(d, tb_get(tb), tb_len(tb));
   diag_show_source(d, false);
   diag_emit(d);

   vpi_release_handle(argv);
   vpi_release_handle(call);

   return 0;
}

static PLI_INT32 fatal_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);

   vpiHandle status = vpi_scan(argv);
   vpi_release_handle(status);  // TODO

   LOCAL_TEXT_BUF tb = tb_new();

   ostream_t os = {
      .callback = tb_ostream_write,
      .context = tb,
      .charset = CHARSET_ISO88591,
   };

   verilog_printf(&os, 'd', argv);

   diag_t *d = diag_new(DIAG_FATAL, NULL);
   diag_write(d, tb_get(tb), tb_len(tb));
   diag_show_source(d, false);
   diag_emit(d);

   vpi_release_handle(argv);
   vpi_release_handle(call);

   jit_abort_with_status(1);
   return 0;
}

static PLI_INT32 monitoron_tf(PLI_BYTE8 *userdata)
{
   vpi_enable_monitor(userdata != NULL);
   return 0;
}

typedef struct {
   FILE       *file;
   const char *name;
   int         line;
} mem_reader_t;

static int readmem_getc(mem_reader_t *r)
{
   // Read one character treating a comment as a space

   int ch = fgetc(r->file);
   if (ch == '/') {
      const int next = fgetc(r->file);
      if (next == '/') {
         while ((ch = fgetc(r->file)) != EOF && ch != '\n');
      }
      else if (next == '*') {
         int last = ' ';
         while ((ch = fgetc(r->file)) != EOF && (last != '*' || ch != '/')) {
            if (ch == '\n')
               r->line++;
            last = ch;
         }

         return ch == EOF ? EOF : ' ';
      }
      else
         ungetc(next, r->file);
   }

   if (ch == '\n')
      r->line++;

   return ch;
}

static bool readmem_token(mem_reader_t *r, text_buf_t *tb, int *line)
{
   int ch;
   while ((ch = readmem_getc(r)) != EOF && isspace_iso88591(ch));

   *line = r->line;
   tb_rewind(tb);

   for (; ch != EOF && !isspace_iso88591(ch); ch = readmem_getc(r)) {
      tb_append(tb, ch);
   }

   return tb_len(tb) > 0;
}

static bool memory_range(const char *task, const vpi_memory_t *mem, bool write,
                         vpiHandle argv, int64_t *start, int64_t *finish,
                         bool *flat)
{
   *start = mem->low;
   *finish = mem->high;

   int64_t *bounds[] = { start, finish };
   for (int i = 0; i < ARRAY_LEN(bounds); i++) {
      vpiHandle arg = vpi_scan(argv);
      if (arg == NULL)
         return true;

      if (vpi_get(vpiType, arg) != vpiOperation
          || vpi_get(vpiOpType, arg) != vpiNullOp)
         *bounds[i] = get_int_arg(arg);

      vpi_release_handle(arg);

      if (*bounds[i] >= mem->low && *bounds[i] <= mem->high)
         continue;
      else if (bounds[i] == finish && !write) {
         // The standard says that the addresses are those of the first
         // dimension only but other simulators count every word
         const int64_t total = (mem->high - mem->low + 1) * mem->per_addr;
         *flat = mem->per_addr > 1 && *start >= 0
            && *finish > mem->high && *finish < total;

         if (*flat)
            jit_msg(NULL, DIAG_WARN, "%s finish address %"PRIi64" is outside "
                    "the range of the first dimension of the memory "
                    "[%"PRIi64":%"PRIi64"]: the addresses are taken as the "
                    "numbers of the single words", task, *finish, mem->low,
                    mem->high);
         else {
            // Load the part of the file that fits
            jit_msg(NULL, DIAG_WARN, "%s finish address %"PRIi64" is outside "
                    "the range of the memory [%"PRIi64":%"PRIi64"]", task,
                    *finish, mem->low, mem->high);
            *finish = *finish < mem->low ? mem->low : mem->high;
         }
      }
      else {
         jit_msg(NULL, DIAG_ERROR, "%s address %"PRIi64" is outside the "
                 "range of the memory [%"PRIi64":%"PRIi64"]", task, *bounds[i],
                 mem->low, mem->high);
         vpi_release_handle(argv);
         return false;
      }
   }

   vpi_release_handle(argv);
   return true;
}

static void read_memory(mem_reader_t *r, const char *task, vpi_memory_t *mem,
                        int64_t start, int64_t finish, bool flat,
                        bool binary)
{
   const int64_t step = start > finish ? -1 : 1;
   const unsigned per_addr = flat ? 1 : mem->per_addr;
   const int64_t low = MIN(start, finish), high = MAX(start, finish);
   const int nwords = (mem->width + 63) / 64;

   uint64_t *bits LOCAL = xmalloc_array(nwords * 2, sizeof(uint64_t));
   LOCAL_TEXT_BUF tb = tb_new();

   int64_t addr = start, count = 0;
   unsigned nth = 0;
   bool has_addr = false;
   int line;
   while (readmem_token(r, tb, &line)) {
      if (tb_get(tb)[0] == '@') {
         char *end;
         errno = 0;
         const int64_t to = strtoll(tb_get(tb) + 1, &end, 16);
         if (*end != '\0' || end == tb_get(tb) + 1 || errno != 0) {
            jit_msg(NULL, DIAG_ERROR, "%s:%d: invalid address %s", r->name,
                    line, tb_get(tb));
            return;
         }
         else if (to < low || to > high) {
            jit_msg(NULL, DIAG_ERROR, "%s:%d: address %s is outside the "
                    "range %"PRIi64" to %"PRIi64, r->name, line, tb_get(tb),
                    start, finish);
            return;
         }

         addr = to;
         nth = 0;
         has_addr = true;
         continue;
      }

      if (addr < low || addr > high) {
         jit_msg(NULL, DIAG_WARN, "%s:%d: too many words in file for %s "
                 "into addresses %"PRIi64" to %"PRIi64, r->name, line, task,
                 start, finish);
         return;
      }

      s_vpi_value val = {
         .format = binary ? vpiBinStrVal : vpiHexStrVal,
         .value.str = (PLI_BYTE8 *)tb_get(tb),
      };

      if (!vpi_parse_number(&val, mem->width, bits, bits + nwords)) {
         jit_msg(NULL, DIAG_ERROR, "%s:%d: invalid %s number %s", r->name,
                 line, binary ? "binary" : "hexadecimal", tb_get(tb));
         return;
      }

      if (flat)
         vpi_put_word(mem, mem->low + addr / mem->per_addr,
                      addr % mem->per_addr, bits, bits + nwords);
      else
         vpi_put_word(mem, addr, nth, bits, bits + nwords);

      count++;

      if (++nth == per_addr) {
         nth = 0;
         addr += step;
      }
   }

   // See 1800-2023 section 21.4
   const int64_t expect = (high - low + 1) * per_addr;
   if (!has_addr && count < expect)
      jit_msg(NULL, DIAG_WARN, "%s: too few words in file for %s into "
              "addresses %"PRIi64" to %"PRIi64": expected %"PRIi64" but "
              "found %"PRIi64, r->name, task, start, finish, expect, count);
}

typedef struct {
   mem_reader_t r;
   file_handle_t handle;
   char         *name;
   int64_t       addr;
   int64_t       start;
   int64_t       finish;
   int           step;
   bool          bounded;
   bool          binary;
} mem_loop_t;

static A(mem_loop_t) mem_loops;

static PLI_INT32 openmem_tf(PLI_BYTE8 *userdata)
{
   // First part of $readmemh and $readmemb for a memory which is an
   // associative or dynamic array, see vlog_simp_readmem

   vpiHandle args[3];
   scan_args(args, 3);

   mem_loop_t l = { .step = 1, .binary = userdata[0] == 'b' };

   char *file_name LOCAL = args[0] != NULL ? get_string_arg(args[0]) : NULL;
   if (file_name == NULL)
      jit_msg(NULL, DIAG_FATAL, "invalid file name for $readmem%c",
              userdata[0]);

   int64_t *bounds[] = { &l.addr, &l.finish };
   for (int i = 0; i < 2; i++) {
      if (args[i + 1] != NULL) {
         s_vpi_value value = { .format = vpiVectorVal };
         vpi_get_value(args[i + 1], &value);

         uint64_t bits = value.value.vector[0].aval;
         if (vpi_get(vpiSize, args[i + 1]) > 32)
            bits |= (uint64_t)value.value.vector[1].aval << 32;

         *bounds[i] = bits;
      }
   }

   l.start = l.addr;
   l.bounded = args[2] != NULL;
   if (l.bounded && l.finish < l.addr)
      l.step = -1;

   release_args(args, 3);

   l.handle = file_open(file_name, FILE_READ);
   FILE *f = file_stream(l.handle);
   if (f == NULL)
      jit_msg(NULL, DIAG_FATAL, "failed to open %s: %s", file_name,
              strerror(errno));

   l.name = xstrdup(file_name);
   l.r = (mem_reader_t){ .file = f, .name = l.name, .line = 1 };

   int nth = 0;
   for (; nth < mem_loops.count && mem_loops.items[nth].name != NULL; nth++);

   if (nth == mem_loops.count)
      APUSH(mem_loops, l);
   else
      mem_loops.items[nth] = l;

   put_int_result(nth);
   return 0;
}

static bool next_word(mem_loop_t *l, text_buf_t *tb)
{
   int line;
   while (readmem_token(&(l->r), tb, &line)) {
      if (tb_get(tb)[0] == '@') {
         char *end;
         errno = 0;
         const uint64_t to = strtoull(tb_get(tb) + 1, &end, 16);
         if (*end != '\0' || end == tb_get(tb) + 1 || errno != 0) {
            jit_msg(NULL, DIAG_ERROR, "%s:%d: invalid address %s", l->name,
                    line, tb_get(tb));
            return false;
         }
         else if (l->bounded && ((int64_t)to < MIN(l->start, l->finish)
                                 || (int64_t)to > MAX(l->start, l->finish))) {
            jit_msg(NULL, DIAG_ERROR, "%s:%d: address %s is outside the "
                    "range %"PRIi64" to %"PRIi64, l->name, line, tb_get(tb),
                    l->start, l->finish);
            return false;
         }

         l->addr = to;
      }
      else if (l->bounded && (l->finish - l->addr) * l->step < 0) {
         jit_msg(NULL, DIAG_WARN, "%s:%d: too many words in file for "
                 "$readmem%c up to address %"PRIi64, l->name, line,
                 l->binary ? 'b' : 'h', l->finish);
         return false;
      }
      else
         return true;
   }

   return false;
}

static PLI_INT32 nextmem_tf(PLI_BYTE8 *userdata)
{
   // Read the next word and its address, returns zero at the end

   vpiHandle args[3];
   const bool ok = scan_args(args, 3);
   assert(ok); (void)ok;

   const int nth = get_int_arg(args[0]);
   assert(nth >= 0 && nth < mem_loops.count);

   mem_loop_t *l = &(mem_loops.items[nth]);

   LOCAL_TEXT_BUF tb = tb_new();
   const bool more = next_word(l, tb);
   if (more) {
      s_vpi_vecval addr[2] = {
         { .aval = l->addr & UINT32_MAX },
         { .aval = (uint64_t)l->addr >> 32 }
      };

      s_vpi_value a = { .format = vpiVectorVal, .value.vector = addr };
      vpi_put_value(args[1], &a, NULL, 0);

      s_vpi_value d = {
         .format = l->binary ? vpiBinStrVal : vpiHexStrVal,
         .value.str = (PLI_BYTE8 *)tb_get(tb),
      };
      vpi_put_value(args[2], &d, NULL, 0);

      l->addr += l->step;
   }
   else {
      file_close(l->handle);
      free(l->name);
      l->name = NULL;
   }

   release_args(args, 3);
   put_int_result(more);
   return 0;
}

static void write_memory(FILE *f, vpi_memory_t *mem, int64_t start,
                         int64_t finish, bool binary)
{
   const int nwords = (mem->width + 63) / 64;
   uint64_t *bits LOCAL = xmalloc_array(nwords * 2, sizeof(uint64_t));
   LOCAL_TEXT_BUF tb = tb_new();

   const int64_t step = start > finish ? -1 : 1;
   for (int64_t addr = start; addr != finish + step; addr += step) {
      for (unsigned i = 0; i < mem->per_addr; i++) {
         vpi_get_word(mem, addr, i, bits, bits + nwords);

         tb_rewind(tb);

         s_vpi_value val = { .format = binary ? vpiBinStrVal : vpiHexStrVal };
         vpi_format_number(mem->width, false, bits, bits + nwords, &val, tb);

         fprintf(f, "%s\n", val.value.str);
      }
   }
}

static PLI_INT32 readmem_tf(PLI_BYTE8 *userdata)
{
   const bool binary = userdata[0] == 'b', write = userdata[1] == 'w';

   char task[16];
   checked_sprintf(task, sizeof(task), "$%smem%c", write ? "write" : "read",
                   userdata[0]);

   vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
   vpiHandle argv = vpi_iterate(vpiArgument, callh);
   vpi_release_handle(callh);

   vpiHandle file_arg = vpi_scan(argv);
   vpiHandle mem_arg = file_arg != NULL ? vpi_scan(argv) : NULL;

   if (mem_arg == NULL)
      jit_msg(NULL, DIAG_FATAL, "missing argument for %s", task);

   s_vpi_value file = { .format = vpiStringVal };
   vpi_get_value(file_arg, &file);
   if (vpi_chk_error(NULL))
      jit_msg(NULL, DIAG_FATAL, "invalid file name for %s", task);

   char *file_name LOCAL = xstrdup(file.value.str);
   vpi_release_handle(file_arg);

   vpi_memory_t mem;
   const bool ok = vpi_open_memory(mem_arg, &mem);
   vpi_release_handle(mem_arg);

   if (!ok)
      jit_msg(NULL, DIAG_FATAL, "second argument of %s must be a memory",
              task);

   bool flat = false;
   int64_t start, finish;
   if (!memory_range(task, &mem, write, argv, &start, &finish, &flat)) {
      vpi_close_memory(&mem, false);
      return 0;
   }

   file_handle_t fh = file_open(file_name, write ? FILE_WRITE : FILE_READ);
   FILE *f = file_stream(fh);
   if (f == NULL) {
      const int saved_errno = errno;
      vpi_close_memory(&mem, false);
      jit_msg(NULL, DIAG_FATAL, "failed to open %s: %s",
              file_name, strerror(saved_errno));
   }

   if (write)
      write_memory(f, &mem, start, finish, binary);
   else {
      mem_reader_t r = { .file = f, .name = file_name, .line = 1 };
      read_memory(&r, task, &mem, start, finish, flat, binary);
   }

   file_close(fh);
   vpi_close_memory(&mem, !write);
   return 0;
}

static PLI_INT32 time_tf(PLI_BYTE8 *userdata)
{
   rt_model_t *m = get_model();
   const int64_t now = model_now(m, NULL);

   s_vpi_time timeval = {
      .type = vpiSimTime,
      .high = now >> 32,
      .low  = now & 0xffffffff
   };

   s_vpi_value result = {
      .format = vpiTimeVal,
      .value = { .time = &timeval },
   };

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 realtime_tf(PLI_BYTE8 *userdata)
{
   rt_model_t *m = get_model();
   const int64_t now = model_now(m, NULL);

   s_vpi_value result = {
      .format = vpiRealVal,
      .value = { .real = now },
   };

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 stime_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   // The parser adds the length of the time unit as an argument
   uint64_t scale = 1;
   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = argv != NULL ? vpi_scan(argv) : NULL;
   if (arg != NULL) {
      s_vpi_value value = { .format = vpiRealVal };
      vpi_get_value(arg, &value);
      scale = value.value.real;

      vpi_release_handle(arg);
      vpi_release_handle(argv);
   }

   const uint64_t now = model_now(get_model(), NULL);

   s_vpi_value result = {
      .format = vpiIntVal,
      .value = { .integer = (now + scale / 2) / scale },
   };
   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static void init_random_seeds(void)
{
   if (!random_init) {
      // The sequence is the same for every run unless there is a seed on
      // the command line, see 1800-2023 section 20.14.1
      random_seed = urandom_seed = opt_get_int(OPT_VERILOG_SEED);
      random_init = true;
   }
}

static uint32_t next_urandom(void)
{
   init_random_seeds();
   return rtl_dist_uniform(&urandom_seed, INT32_MIN, INT32_MAX);
}

static PLI_INT32 urandom_tf(PLI_BYTE8 *userdata)
{
   vpiHandle seed;
   if (scan_args(&seed, 1)) {
      init_random_seeds();
      urandom_seed = get_int_arg(seed);
      vpi_release_handle(seed);
   }

   put_int_result(next_urandom());
   return 0;
}

static PLI_INT32 urandom_range_tf(PLI_BYTE8 *userdata)
{
   vpiHandle args[2];
   scan_args(args, 2);

   uint32_t max = args[0] != NULL ? get_int_arg(args[0]) : UINT32_MAX;
   uint32_t min = args[1] != NULL ? get_int_arg(args[1]) : 0;
   release_args(args, 2);

   if (min > max) {
      const uint32_t tmp = min;
      min = max;
      max = tmp;
   }

   const uint64_t range = (uint64_t)max - min + 1;
   put_int_result(min + next_urandom() * range / (UINT64_C(1) << 32));
   return 0;
}

static uint64_t get_weight_arg(vpiHandle arg)
{
   s_vpi_value value = { .format = vpiVectorVal };
   vpi_get_value(arg, &value);

   if (vpi_chk_error(NULL))
      return 0;

   uint64_t result = 0;
   const int nwords = MIN((vpi_get(vpiSize, arg) + 31) / 32, 2);
   for (int i = 0; i < nwords; i++) {
      const s_vpi_vecval *v = &(value.value.vector[i]);
      result |= (uint64_t)(PLI_UINT32)(v->aval & ~v->bval) << (i * 32);
   }

   return result;
}

static PLI_INT32 randcase_tf(PLI_BYTE8 *userdata)
{
   // Returns the number of the branch to execute in a randcase statement or
   // -1 if all the weights are zero, see 1800-2023 section 18.16

   int nweights = 0, max = 0;
   uint64_t *weights LOCAL = NULL, sum = 0;

   vpiHandle argv = iterate_args(), arg;
   while (argv != NULL && (arg = vpi_scan(argv)) != NULL) {
      if (nweights == max) {
         max = MAX(max * 2, 8);
         weights = xrealloc_array(weights, max, sizeof(uint64_t));
      }

      sum += (weights[nweights++] = get_weight_arg(arg));
      vpi_release_handle(arg);
   }

   int nth = -1;
   if (sum == 0)
      jit_msg(NULL, DIAG_WARN, "all the weights of the randcase statement "
              "are zero");
   else {
      uint64_t pick = next_urandom();
      if (sum <= UINT32_MAX)
         pick = pick * sum >> 32;
      else
         pick = (pick << 32 | next_urandom()) % sum;

      for (nth = 0; pick >= weights[nth]; nth++)
         pick -= weights[nth];
   }

   put_int_result(nth);
   return 0;
}

static PLI_INT32 randomize_tf(PLI_BYTE8 *userdata)
{
   // Each variable is followed by the number of values of an enumeration
   // and these values

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   const bool is_func = vpi_get(vpiType, call) == vpiSysFuncCall;
   vpi_release_handle(call);

   vpiHandle argv = iterate_args(), arg;
   while (argv != NULL && (arg = vpi_scan(argv)) != NULL) {
      vpiHandle count = vpi_scan(argv);
      assert(count != NULL);

      const int nvalues = get_int_arg(count);
      vpi_release_handle(count);

      const int nwords = (vpi_get(vpiSize, arg) + 31) / 32;
      s_vpi_vecval *vec LOCAL = xcalloc_array(nwords, sizeof(s_vpi_vecval));

      if (nvalues == 0) {
         for (int i = 0; i < nwords; i++)
            vec[i].aval = next_urandom();
      }
      else {
         const int pick = (uint64_t)next_urandom() * nvalues >> 32;
         for (int i = 0; i < nvalues; i++) {
            vpiHandle e = vpi_scan(argv);
            assert(e != NULL);

            if (i == pick) {
               s_vpi_value value = { .format = vpiVectorVal };
               vpi_get_value(e, &value);

               const int ewords = (vpi_get(vpiSize, e) + 31) / 32;
               memcpy(vec, value.value.vector,
                      MIN(ewords, nwords) * sizeof(s_vpi_vecval));
            }

            vpi_release_handle(e);
         }
      }

      s_vpi_value value = {
         .format = vpiVectorVal,
         .value = { .vector = vec },
      };
      vpi_put_value(arg, &value, NULL, vpiNoDelay);
      vpi_release_handle(arg);
   }

   if (is_func)
      put_int_result(1);

   return 0;
}

static PLI_INT32 dist_tf(PLI_BYTE8 *userdata)
{
   const char which = userdata[0];
   const int nargs = userdata[1] - '0';

   vpiHandle args[3];
   if (!scan_args(args, nargs))
      jit_msg(NULL, DIAG_FATAL, "missing argument for random distribution "
              "function");

   int32_t seed = get_int_arg(args[0]);
   const int32_t p1 = get_int_arg(args[1]);
   const int32_t p2 = nargs > 2 ? get_int_arg(args[2]) : 0;

   int32_t result = 0;
   switch (which) {
   case 'u': result = rtl_dist_uniform(&seed, p1, p2); break;
   case 'n': result = rtl_dist_normal(&seed, p1, p2); break;
   case 'g': result = rtl_dist_erlang(&seed, p1, p2); break;
   case 'e': result = rtl_dist_exponential(&seed, p1); break;
   case 'p': result = rtl_dist_poisson(&seed, p1); break;
   case 'c': result = rtl_dist_chi_square(&seed, p1); break;
   case 't': result = rtl_dist_t(&seed, p1); break;
   }

   s_vpi_value value = {
      .format = vpiIntVal,
      .value = { .integer = seed },
   };
   vpi_put_value(args[0], &value, NULL, vpiNoDelay);

   release_args(args, nargs);
   put_int_result(result);
   return 0;
}

static PLI_INT32 random_tf(PLI_BYTE8 *userdata)
{
   init_random_seeds();

   int32_t a_seed = random_seed;

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);

   vpiHandle seed = vpi_scan(argv);
   if (seed != NULL) {
      s_vpi_value val = { .format = vpiIntVal };
      vpi_get_value(seed, &val);

      a_seed = val.value.integer;
   }

   vpi_release_handle(argv);

   s_vpi_value result = {
      .format = vpiIntVal,
      .value = { .integer = rtl_dist_uniform(&a_seed, INT32_MIN, INT32_MAX) },
   };

   vpi_put_value(call, &result, NULL, 0);

   if (seed != NULL) {
      s_vpi_value next_seed = {
         .format = vpiIntVal,
         .value = { .integer = a_seed },
      };
      vpi_put_value(seed, &next_seed, NULL, 0);
      vpi_release_handle(seed);
   }
   else
      random_seed = a_seed;

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 clog2_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = argv != NULL ? vpi_scan(argv) : NULL;
   if (arg == NULL) {
      errorf("$clog2 must have an argument");
      jit_abort_with_status(1);
   }

   // The argument is unsigned and can have any width: see 1800-2023
   // section 20.8.1

   int log2 = 0;
   if (vpi_is_real(arg)) {
      s_vpi_value value = { .format = vpiIntVal };
      vpi_get_value(arg, &value);

      log2 = ilog2(value.value.integer);
   }
   else {
      s_vpi_value value = { .format = vpiBinStrVal };
      vpi_get_value(arg, &value);

      const char *first = strchr(value.value.str, '1');
      if (first != NULL)
         log2 = strlen(first) - (strchr(first + 1, '1') == NULL);
   }

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   s_vpi_value result = {
      .format = vpiIntVal,
      .value = { .integer = log2 },
   };

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 countbits_tf(PLI_BYTE8 *userdata)
{
   // Number of bits of the first argument that have the value of one of the
   // control bits, see 1800-2023 section 20.9.  The other functions have no
   // control bits and count ones.

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   char match[5] = "1";
   if (*userdata == 'n') {
      vpiHandle control;
      int nmatch = 0;
      while ((control = vpi_scan(argv))) {
         s_vpi_value value = { .format = vpiBinStrVal };
         vpi_get_value(control, &value);

         // Only the least significant bit is used
         const size_t len = strlen(value.value.str);
         const char bit = len > 0 ? value.value.str[len - 1] : '0';

         match[nmatch] = '\0';
         if (strchr(match, bit) == NULL)
            match[nmatch++] = bit;

         vpi_release_handle(control);
      }

      match[nmatch] = '\0';
   }

   s_vpi_value value = { .format = vpiBinStrVal };
   vpi_get_value(arg, &value);

   int total = 0;
   for (const char *p = value.value.str; *p != '\0'; p++) {
      if (strchr(match, *p) != NULL)
         total++;
   }

   vpi_release_handle(arg);
   if (*userdata != 'n')
      vpi_release_handle(argv);

   if (*userdata == 'h')
      total = (total == 1);
   else if (*userdata == '0')
      total = (total <= 1);

   s_vpi_value result = {
      .format = vpiIntVal,
      .value = { .integer = total },
   };

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 rtoi_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   s_vpi_value value = { .format = vpiRealVal };
   vpi_get_value(arg, &value);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   s_vpi_vecval xval = { .aval = UINT32_MAX, .bval = UINT32_MAX };
   s_vpi_value result;
   if (isfinite(value.value.real)) {
      const double truncated = trunc(value.value.real);
      double wrapped = fmod(truncated, 4294967296.0);
      if (wrapped < 0.0)
         wrapped += 4294967296.0;

      result.format = vpiIntVal;
      result.value.integer = (uint32_t)wrapped;
   }
   else {
      result.format = vpiVectorVal;
      result.value.vector = &xval;
   }

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 itor_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   // An integer may have more than 32 bits
   const bool is_real = vpi_is_real(arg);
   s_vpi_value value = { .format = is_real ? vpiIntVal : vpiRealVal };
   vpi_get_value(arg, &value);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   s_vpi_value result = {
      .format = vpiRealVal,
      .value = {
         .real = is_real ? value.value.integer : value.value.real
      },
   };

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 realtobits_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   s_vpi_value value = { .format = vpiRealVal };
   vpi_get_value(arg, &value);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   uint64_t bits;
   memcpy(&bits, &value.value.real, sizeof(bits));

   // Returned like a time value as both are 64-bit unsigned
   s_vpi_time timeval = {
      .type = vpiSimTime,
      .high = bits >> 32,
      .low  = bits & 0xffffffff
   };

   s_vpi_value result = {
      .format = vpiTimeVal,
      .value = { .time = &timeval },
   };

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 bitstoreal_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   s_vpi_value value = { .format = vpiHexStrVal };
   vpi_get_value(arg, &value);

   // Low 64 bits of the argument, an undefined value gives zero
   const char *str = value.value.str;
   const size_t len = strlen(str);
   const uint64_t bits = strtoull(str + (len > 16 ? len - 16 : 0), NULL, 16);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   s_vpi_value result = { .format = vpiRealVal };
   memcpy(&result.value.real, &bits, sizeof(bits));

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 shortrealtobits_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   s_vpi_value value = { .format = vpiRealVal };
   vpi_get_value(arg, &value);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   const float real = value.value.real;
   uint32_t bits;
   memcpy(&bits, &real, sizeof(bits));

   s_vpi_vecval vec = { .aval = bits };
   s_vpi_value result = { .format = vpiVectorVal, .value = { .vector = &vec } };
   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 bits32_size(PLI_BYTE8 *userdata)
{
   return 32;
}

static PLI_INT32 bitstoshortreal_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   s_vpi_value value = { .format = vpiHexStrVal };
   vpi_get_value(arg, &value);

   // Low 32 bits of the argument, an undefined value gives zero
   const char *str = value.value.str;
   const size_t len = strlen(str);
   const uint32_t bits = strtoull(str + (len > 8 ? len - 8 : 0), NULL, 16);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   float real;
   memcpy(&real, &bits, sizeof(bits));

   s_vpi_value result = { .format = vpiRealVal, .value = { .real = real } };
   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 real_unary_tf(double (*fn)(double))
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   s_vpi_value value = { .format = vpiRealVal };
   vpi_get_value(arg, &value);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   s_vpi_value result = {
      .format = vpiRealVal,
      .value = { .real = (*fn)(value.value.real) },
   };

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 real_binary_tf(double (*fn)(double, double))
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle left = vpi_scan(argv);
   vpiHandle right = vpi_scan(argv);
   assert(left != NULL);
   assert(right != NULL);

   s_vpi_value lval = { .format = vpiRealVal };
   s_vpi_value rval = { .format = vpiRealVal };
   vpi_get_value(left, &lval);
   vpi_get_value(right, &rval);

   vpi_release_handle(left);
   vpi_release_handle(right);
   vpi_release_handle(argv);

   s_vpi_value result = {
      .format = vpiRealVal,
      .value = { .real = (*fn)(lval.value.real, rval.value.real) },
   };

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 pow_tf(PLI_BYTE8 *userdata)
{
   return real_binary_tf(pow);
}

static PLI_INT32 atan2_tf(PLI_BYTE8 *userdata)
{
   return real_binary_tf(atan2);
}

static PLI_INT32 hypot_tf(PLI_BYTE8 *userdata)
{
   return real_binary_tf(hypot);
}

static PLI_INT32 sqrt_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(sqrt);
}

static PLI_INT32 sin_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(sin);
}

static PLI_INT32 cos_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(cos);
}

static PLI_INT32 tan_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(tan);
}

static PLI_INT32 asin_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(asin);
}

static PLI_INT32 acos_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(acos);
}

static PLI_INT32 atan_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(atan);
}

static PLI_INT32 sinh_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(sinh);
}

static PLI_INT32 cosh_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(cosh);
}

static PLI_INT32 tanh_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(tanh);
}

static PLI_INT32 asinh_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(asinh);
}

static PLI_INT32 acosh_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(acosh);
}

static PLI_INT32 atanh_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(atanh);
}

static PLI_INT32 ln_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(log);
}

static PLI_INT32 log10_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(log10);
}

static PLI_INT32 exp_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(exp);
}

static PLI_INT32 ceil_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(ceil);
}

static PLI_INT32 floor_tf(PLI_BYTE8 *userdata)
{
   return real_unary_tf(floor);
}

static s_vpi_systf_data builtins[] = {
   {
      .type      = vpiSysTask,
      .tfname    = "$display",
      .calltf    = display_tf,
      .user_data = "d"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$displayb",
      .calltf    = display_tf,
      .user_data = "b"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$displayh",
      .calltf    = display_tf,
      .user_data = "h"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$displayo",
      .calltf    = display_tf,
      .user_data = "o"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$write",
      .calltf    = write_tf,
      .user_data = "d"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$writeb",
      .calltf    = write_tf,
      .user_data = "b"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$writeh",
      .calltf    = write_tf,
      .user_data = "h"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$writeo",
      .calltf    = write_tf,
      .user_data = "o"
   },
   {
      .type   = vpiSysTask,
      .tfname = "$finish",
      .calltf = finish_tf
   },
   {
      .type   = vpiSysTask,
      .tfname = "$stop",
      .calltf = stop_tf
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$info",
      .calltf    = diag_tf,
      .user_data = (void *)DIAG_NOTE,
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$warning",
      .calltf    = diag_tf,
      .user_data = (void *)DIAG_WARN,
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$error",
      .calltf    = diag_tf,
      .user_data = (void *)DIAG_ERROR,
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fatal",
      .calltf    = fatal_tf,
   },
   {
      .type   = vpiSysTask,
      .tfname = "$timeformat",
      .calltf = timeformat_tf
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$strobe",
      .calltf    = display_tf,
      .user_data = "d"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$strobeb",
      .calltf    = display_tf,
      .user_data = "b"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$strobeh",
      .calltf    = display_tf,
      .user_data = "h"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$strobeo",
      .calltf    = display_tf,
      .user_data = "o"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$monitor",
      .calltf    = display_tf,
      .user_data = "d"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$monitorb",
      .calltf    = display_tf,
      .user_data = "b"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$monitorh",
      .calltf    = display_tf,
      .user_data = "h"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$monitoro",
      .calltf    = display_tf,
      .user_data = "o"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fstrobe",
      .calltf    = fdisplay_tf,
      .user_data = "dn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fstrobeb",
      .calltf    = fdisplay_tf,
      .user_data = "bn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fstrobeh",
      .calltf    = fdisplay_tf,
      .user_data = "hn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fstrobeo",
      .calltf    = fdisplay_tf,
      .user_data = "on"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fmonitor",
      .calltf    = fdisplay_tf,
      .user_data = "dn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fmonitorb",
      .calltf    = fdisplay_tf,
      .user_data = "bn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fmonitorh",
      .calltf    = fdisplay_tf,
      .user_data = "hn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fmonitoro",
      .calltf    = fdisplay_tf,
      .user_data = "on"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$monitoron",
      .calltf    = monitoron_tf,
      .user_data = "1"
   },
   {
      .type   = vpiSysTask,
      .tfname = "$monitoroff",
      .calltf = monitoron_tf
   },
   {
      .type   = vpiSysTask,
      .tfname = "$readmemh",
      .calltf = readmem_tf,
      .user_data = "hr"
   },
   {
      .type   = vpiSysTask,
      .tfname = "$readmemb",
      .calltf = readmem_tf,
      .user_data = "br"
   },
   {
      .type   = vpiSysTask,
      .tfname = "$writememh",
      .calltf = readmem_tf,
      .user_data = "hw"
   },
   {
      .type   = vpiSysTask,
      .tfname = "$writememb",
      .calltf = readmem_tf,
      .user_data = "bw"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fdisplay",
      .calltf    = fdisplay_tf,
      .user_data = "dn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fdisplayb",
      .calltf    = fdisplay_tf,
      .user_data = "bn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fdisplayh",
      .calltf    = fdisplay_tf,
      .user_data = "hn"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fdisplayo",
      .calltf    = fdisplay_tf,
      .user_data = "on"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fwrite",
      .calltf    = fdisplay_tf,
      .user_data = "d"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fwriteb",
      .calltf    = fdisplay_tf,
      .user_data = "b"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fwriteh",
      .calltf    = fdisplay_tf,
      .user_data = "h"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$fwriteo",
      .calltf    = fdisplay_tf,
      .user_data = "o"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$swrite",
      .calltf    = swrite_tf,
      .user_data = "d"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$swriteb",
      .calltf    = swrite_tf,
      .user_data = "b"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$swriteh",
      .calltf    = swrite_tf,
      .user_data = "h"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$swriteo",
      .calltf    = swrite_tf,
      .user_data = "o"
   },
   {
      .type   = vpiSysTask,
      .tfname = "$sformat",
      .calltf = sformat_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$sformatf",
      .sysfunctype = vpiSizedFunc,
      .calltf      = sformatf_tf,
      .sizetf      = sformatf_size
   },
   {
      .type   = vpiSysTask,
      .tfname = "$printtimescale",
      .calltf = printtimescale_tf
   },
   {
      .type   = vpiSysTask,
      .tfname = "$dumpfile",
      .calltf = dumpfile_tf
   },
   {
      .type   = vpiSysTask,
      .tfname = "$dumpvars",
      .calltf = dumpvars_tf
   },
   {
      .type   = vpiSysTask,
      .tfname = "$sdf_annotate",
      .calltf = sdf_annotate_tf
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$dumpon",
      .calltf    = dumpctrl_tf,
      .user_data = "1"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$dumpoff",
      .calltf    = dumpctrl_tf,
      .user_data = "0"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$dumpall",
      .calltf    = dumpctrl_tf,
      .user_data = "a"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$dumpflush",
      .calltf    = dumpctrl_tf,
      .user_data = "f"
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$dumplimit",
      .calltf    = dumpctrl_tf,
      .user_data = "l"
   },
   {
      .type   = vpiSysTask,
      .tfname = "$fclose",
      .calltf = fclose_tf
   },
   {
      .type   = vpiSysTask,
      .tfname = "$fflush",
      .calltf = fflush_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$fopen",
      .sysfunctype = vpiIntFunc,
      .calltf      = fopen_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$feof",
      .sysfunctype = vpiIntFunc,
      .calltf      = feof_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$fscanf",
      .sysfunctype = vpiIntFunc,
      .calltf      = fscanf_tf,
      .user_data   = "f"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$sscanf",
      .sysfunctype = vpiIntFunc,
      .calltf      = fscanf_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$test$plusargs",
      .sysfunctype = vpiIntFunc,
      .calltf      = test_plusargs_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$system",
      .sysfunctype = vpiIntFunc,
      .calltf      = system_tf
   },
   {
      .type      = vpiSysTask,
      .tfname    = "$system",
      .calltf    = system_tf,
      .user_data = "t"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$value$plusargs",
      .sysfunctype = vpiIntFunc,
      .calltf      = value_plusargs_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$fgets",
      .sysfunctype = vpiIntFunc,
      .calltf      = fgets_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$nvc_openmemh",
      .sysfunctype = vpiIntFunc,
      .calltf      = openmem_tf,
      .user_data   = "h"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$nvc_openmemb",
      .sysfunctype = vpiIntFunc,
      .calltf      = openmem_tf,
      .user_data   = "b"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$nvc_nextmem",
      .sysfunctype = vpiIntFunc,
      .calltf      = nextmem_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$fgetc",
      .sysfunctype = vpiIntFunc,
      .calltf      = fgetc_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$ungetc",
      .sysfunctype = vpiIntFunc,
      .calltf      = ungetc_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$fread",
      .sysfunctype = vpiIntFunc,
      .calltf      = fread_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$fseek",
      .sysfunctype = vpiIntFunc,
      .calltf      = fseek_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$ftell",
      .sysfunctype = vpiIntFunc,
      .calltf      = ftell_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$rewind",
      .sysfunctype = vpiIntFunc,
      .calltf      = rewind_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$ferror",
      .sysfunctype = vpiIntFunc,
      .calltf      = ferror_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$time",
      .sysfunctype = vpiTimeFunc,
      .calltf      = time_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$realtime",
      .sysfunctype = vpiRealFunc,
      .calltf      = realtime_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$stime",
      .sysfunctype = vpiSizedFunc,
      .calltf      = stime_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$random",
      .sysfunctype = vpiIntFunc,
      .calltf      = random_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$urandom",
      .sysfunctype = vpiSizedFunc,
      .calltf      = urandom_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$urandom_range",
      .sysfunctype = vpiSizedFunc,
      .calltf      = urandom_range_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$nvc_randcase",
      .sysfunctype = vpiIntFunc,
      .calltf      = randcase_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$nvc_randomize",
      .sysfunctype = vpiIntFunc,
      .calltf      = randomize_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$dist_uniform",
      .sysfunctype = vpiIntFunc,
      .calltf      = dist_tf,
      .user_data   = "u3"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$dist_normal",
      .sysfunctype = vpiIntFunc,
      .calltf      = dist_tf,
      .user_data   = "n3"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$dist_erlang",
      .sysfunctype = vpiIntFunc,
      .calltf      = dist_tf,
      .user_data   = "g3"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$dist_exponential",
      .sysfunctype = vpiIntFunc,
      .calltf      = dist_tf,
      .user_data   = "e2"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$dist_poisson",
      .sysfunctype = vpiIntFunc,
      .calltf      = dist_tf,
      .user_data   = "p2"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$dist_chi_square",
      .sysfunctype = vpiIntFunc,
      .calltf      = dist_tf,
      .user_data   = "c2"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$dist_t",
      .sysfunctype = vpiIntFunc,
      .calltf      = dist_tf,
      .user_data   = "t2"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$clog2",
      .sysfunctype = vpiIntFunc,
      .calltf      = clog2_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$countones",
      .sysfunctype = vpiIntFunc,
      .calltf      = countbits_tf,
      .user_data   = "1"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$countbits",
      .sysfunctype = vpiIntFunc,
      .calltf      = countbits_tf,
      .user_data   = "n"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$onehot",
      .sysfunctype = vpiIntFunc,
      .calltf      = countbits_tf,
      .user_data   = "h"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$onehot0",
      .sysfunctype = vpiIntFunc,
      .calltf      = countbits_tf,
      .user_data   = "0"
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$rtoi",
      .sysfunctype = vpiIntFunc,
      .calltf      = rtoi_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$itor",
      .sysfunctype = vpiRealFunc,
      .calltf      = itor_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$realtobits",
      .sysfunctype = vpiTimeFunc,
      .calltf      = realtobits_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$bitstoreal",
      .sysfunctype = vpiRealFunc,
      .calltf      = bitstoreal_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$shortrealtobits",
      .sysfunctype = vpiSizedFunc,
      .calltf      = shortrealtobits_tf,
      .sizetf      = bits32_size
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$bitstoshortreal",
      .sysfunctype = vpiRealFunc,
      .calltf      = bitstoshortreal_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$pow",
      .sysfunctype = vpiRealFunc,
      .calltf      = pow_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$sqrt",
      .sysfunctype = vpiRealFunc,
      .calltf      = sqrt_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$sin",
      .sysfunctype = vpiRealFunc,
      .calltf      = sin_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$cos",
      .sysfunctype = vpiRealFunc,
      .calltf      = cos_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$tan",
      .sysfunctype = vpiRealFunc,
      .calltf      = tan_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$ln",
      .sysfunctype = vpiRealFunc,
      .calltf      = ln_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$log10",
      .sysfunctype = vpiRealFunc,
      .calltf      = log10_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$exp",
      .sysfunctype = vpiRealFunc,
      .calltf      = exp_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$ceil",
      .sysfunctype = vpiRealFunc,
      .calltf      = ceil_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$floor",
      .sysfunctype = vpiRealFunc,
      .calltf      = floor_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$asin",
      .sysfunctype = vpiRealFunc,
      .calltf      = asin_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$acos",
      .sysfunctype = vpiRealFunc,
      .calltf      = acos_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$atan",
      .sysfunctype = vpiRealFunc,
      .calltf      = atan_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$sinh",
      .sysfunctype = vpiRealFunc,
      .calltf      = sinh_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$cosh",
      .sysfunctype = vpiRealFunc,
      .calltf      = cosh_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$tanh",
      .sysfunctype = vpiRealFunc,
      .calltf      = tanh_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$asinh",
      .sysfunctype = vpiRealFunc,
      .calltf      = asinh_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$acosh",
      .sysfunctype = vpiRealFunc,
      .calltf      = acosh_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$atanh",
      .sysfunctype = vpiRealFunc,
      .calltf      = atanh_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$atan2",
      .sysfunctype = vpiRealFunc,
      .calltf      = atan2_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$hypot",
      .sysfunctype = vpiRealFunc,
      .calltf      = hypot_tf
   }
};

bool vpi_is_output_arg(ident_t name, int nth)
{
   // True if a system task may write to this argument

   static const struct {
      const char *name;
      int         first;
      int         last;
   } outputs[] = {
      { "$fgets",  0, 0 },
      { "$fscanf", 2, INT_MAX },
      { "$sscanf", 2, INT_MAX },
      { "$fread",  0, 0 },
      { "$nvc_nextmem", 1, 2 },
      { "$ferror", 1, 1 },
      { "$value$plusargs", 1, 1 },
      { "$random", 0, 0 },
      { "$nvc_randomize", 0, INT_MAX },
      { "$dist_uniform", 0, 0 },
      { "$dist_normal", 0, 0 },
      { "$dist_erlang", 0, 0 },
      { "$dist_exponential", 0, 0 },
      { "$dist_poisson", 0, 0 },
      { "$dist_chi_square", 0, 0 },
      { "$dist_t", 0, 0 },
      { "$sformat", 0, 0 },
      { "$swrite",  0, 0 },
      { "$swriteb", 0, 0 },
      { "$swriteh", 0, 0 },
      { "$swriteo", 0, 0 },
   };

   for (int i = 0; i < ARRAY_LEN(outputs); i++) {
      if (icmp(name, outputs[i].name))
         return nth >= outputs[i].first && nth <= outputs[i].last;
   }

   return false;
}

vpi_defer_t vpi_get_defer(ident_t name)
{
   static const struct {
      const char *name;
      vpi_defer_t kind;
   } tasks[] = {
      { "$strobe",    VPI_DEFER_STROBE },
      { "$strobeb",   VPI_DEFER_STROBE },
      { "$strobeh",   VPI_DEFER_STROBE },
      { "$strobeo",   VPI_DEFER_STROBE },
      { "$fstrobe",   VPI_DEFER_STROBE },
      { "$fstrobeb",  VPI_DEFER_STROBE },
      { "$fstrobeh",  VPI_DEFER_STROBE },
      { "$fstrobeo",  VPI_DEFER_STROBE },
      { "$monitor",   VPI_DEFER_MONITOR },
      { "$monitorb",  VPI_DEFER_MONITOR },
      { "$monitorh",  VPI_DEFER_MONITOR },
      { "$monitoro",  VPI_DEFER_MONITOR },
      { "$fmonitor",  VPI_DEFER_FILE_MONITOR },
      { "$fmonitorb", VPI_DEFER_FILE_MONITOR },
      { "$fmonitorh", VPI_DEFER_FILE_MONITOR },
      { "$fmonitoro", VPI_DEFER_FILE_MONITOR },
   };

   for (int i = 0; i < ARRAY_LEN(tasks); i++) {
      if (icmp(name, tasks[i].name))
         return tasks[i].kind;
   }

   return VPI_DEFER_NONE;
}

void vpi_register_builtins(void)
{
   for (int i = 0; i < ARRAY_LEN(builtins); i++) {
      vpiHandle handle = vpi_register_systf(&builtins[i]);
      if (handle == NULL)
         fatal("failed to register system task %s", builtins[i].tfname);
   }
}

void vpi_reset_builtins(void)
{
   // Called at the end of simulation

   for (int i = 0; i < num_fds; i++) {
      if (fd_files[i].file != NULL)
         fclose(fd_files[i].file);
   }

   for (int i = MCD_FIRST; i < MCD_BITS; i++) {
      if (mcd_files[i] != NULL) {
         fclose(mcd_files[i]);
         mcd_files[i] = NULL;
      }
   }

   free(fd_files);
   fd_files = NULL;
   num_fds = 0;
   last_error = 0;
   random_init = false;

   vpi_dump_free();

   reset_time_format();
}
