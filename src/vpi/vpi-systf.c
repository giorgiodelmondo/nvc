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
#include "diag.h"
#include "ident.h"
#include "jit/jit.h"
#include "rt/fileio.h"
#include "option.h"
#include "printf.h"
#include "rt/model.h"
#include "svrand.h"
#include "thread.h"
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
   char pad;
} format_spec_t;

static const format_spec_t default_spec = { -1, -1, false, ' ' };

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
      if (width < 0 && !vpi_is_real(arg))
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

static bool format_time_integer(text_buf_t *tb, uint64_t value, int64_t unit,
                                int64_t scale, int precision)
{
   // Print value * unit / scale rounded to precision decimal places

   uint64_t num;
   if (__builtin_mul_overflow(value, unit, &num))
      return false;

   uint64_t whole = num / scale, rem = num % scale;

   char *frac LOCAL = xmalloc(precision + 1);
   for (int i = 0; i < precision; i++) {
      rem *= 10;
      frac[i] = '0' + rem / scale;
      rem %= scale;
   }

   if (rem * 2 >= scale) {
      int i = precision - 1;
      for (; i >= 0 && frac[i] == '9'; i--)
         frac[i] = '0';

      if (i >= 0)
         frac[i]++;
      else
         whole++;
   }

   tb_printf(tb, "%"PRIu64, whole);

   if (precision > 0) {
      tb_append(tb, '.');
      tb_catn(tb, frac, precision);
   }

   return true;
}

static void format_time(ostream_t *out, vpiHandle arg, int fwidth)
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

   const char *str = argval.value.str;
   const bool neg = str[0] == '-';
   char *end;
   const uint64_t value = strtoull(str + neg, &end, 10);

   if (*end != '\0' || end == str + neg)
      tb_cat(tb, str);   // Unknown value
   else {
      // The decimal string is rounded if the argument is a real number
      s_vpi_value realval = { .format = vpiRealVal };
      vpi_get_value(arg, &realval);

      const double real = realval.value.real;
      const double sign = neg ? -1.0 : 1.0;

      if (real != sign * (double)value)
         tb_printf(tb, "%.*f", time_format.precision, real * unit / scale);
      else {
         if (neg && value != 0)
            tb_append(tb, '-');

         if (!format_time_integer(tb, value, unit, scale,
                                  time_format.precision)) {
            tb_rewind(tb);
            tb_printf(tb, "%.*f", time_format.precision,
                      real * unit / scale);
         }
      }
   }

   const char *suffix = time_format.suffix ?: "";
   const int len = tb_len(tb) + strlen(suffix);
   const int width = fwidth >= 0 ? fwidth : time_format.min_width;

   for (int i = len; i < width; i++)
      ostream_putc(out, ' ');

   ostream_write(out, tb_get(tb), tb_len(tb));
   ostream_puts(out, suffix);

   tb_free(tb);
}

static void format_strength(ostream_t *out, vpiHandle arg)
{
   // See 1800-2023 section 21.2.1.5

   s_vpi_value argval = { .format = vpiStrengthVal };
   vpi_get_value(arg, &argval);

   if (vpi_chk_error(NULL)) {
      jit_msg(NULL, DIAG_WARN, "argument of format specifier '%%v' must be "
              "a net or variable");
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

static void format_radix(ostream_t *out, vpiHandle arg, char radix,
                         const format_spec_t *spec)
{
   switch (radix) {
   case 't':
      format_time(out, arg, spec->width);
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
         case 'u':
         case 'z':
            {
               jit_msg(NULL, DIAG_WARN, "format specifier '%%%c' is not "
                       "supported", *p);

               vpiHandle arg = vpi_scan(it);
               if (arg != NULL)
                  vpi_release_handle(arg);
            }
            break;
         case '\0':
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

   if (nargs == 0) {
      // Without arguments restore the defaults
      free(time_format.suffix);
      time_format = (time_format_t){
         .units     = INT_MIN,
         .precision = 0,
         .suffix    = NULL,
         .min_width = 20,
      };
   }

   return 0;
}

static FILE *get_file_stream(vpiHandle arg)
{
   s_vpi_value value = { .format = vpiIntVal };
   vpi_get_value(arg, &value);

   PLI_INT32 fd = value.value.integer;

   switch (fd) {
   case 0: return stdin;
   case 1: return stdout;
   case 2: return stderr;
   default:
      {
         FILE *f = file_stream(fd);
         if (f == NULL)
            jit_msg(NULL, DIAG_FATAL, "invalid file descriptor %d", fd);

         return f;
      }
   }
}

static PLI_INT32 fopen_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle file_arg = vpi_scan(argv);
   if (file_arg == NULL) {
      put_int_result(0);
      vpi_release_handle(argv);
      vpi_release_handle(call);
      return 0;
   }

   s_vpi_value file = { .format = vpiStringVal };
   vpi_get_value(file_arg, &file);
   char *file_name LOCAL = xstrdup(file.value.str);

   const char *mode_str = "w";
   char *mode_copy LOCAL = NULL;
   vpiHandle mode_arg = vpi_scan(argv);
   if (mode_arg != NULL) {
      s_vpi_value mode = { .format = vpiStringVal };
      vpi_get_value(mode_arg, &mode);
      mode_copy = xstrdup(mode.value.str);
      mode_str = mode_copy;
      vpi_release_handle(mode_arg);
   }

   const bool has_plus = strchr(mode_str, '+') != NULL;
   file_mode_t fmode = FILE_READ;
   switch (mode_str[0]) {
   case 'r': fmode = has_plus ? FILE_READ_WRITE : FILE_READ; break;
   case 'w': fmode = has_plus ? FILE_READ_WRITE : FILE_WRITE; break;
   case 'a': fmode = has_plus ? FILE_READ_WRITE : FILE_APPEND; break;
   default:
      jit_msg(NULL, DIAG_FATAL, "invalid file mode \"%s\"", mode_str);
   }

   file_handle_t fh = file_open(file_name, fmode);
   put_int_result(fh);

   vpi_release_handle(file_arg);
   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 fclose_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle fd_arg = vpi_scan(argv);
   if (fd_arg != NULL) {
      const PLI_INT32 fd = get_int_arg(fd_arg);
      vpi_close_monitors(fd);
      if (fd != 1 && fd != 2 && !file_close(fd))
         jit_msg(NULL, DIAG_FATAL, "$fclose called with invalid file "
                 "descriptor %d", fd);
      vpi_release_handle(fd_arg);
   }

   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 fflush_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle fd_arg = vpi_scan(argv);
   if (fd_arg == NULL)
      fflush(NULL);
   else {
      FILE *f = get_file_stream(fd_arg);
      fflush(f);
      vpi_release_handle(fd_arg);
   }

   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 feof_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle fd_arg = vpi_scan(argv);
   PLI_INT32 result = 1;
   if (fd_arg != NULL) {
      FILE *f = get_file_stream(fd_arg);
      result = feof(f);
      vpi_release_handle(fd_arg);
   }

   put_int_result(result);
   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 fdisplay_tf(PLI_BYTE8 *userdata)
{
   const char *fmt = (const char *)userdata;
   const bool newline = fmt[1] == 'n';

   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle fd_arg = vpi_scan(argv);
   if (fd_arg != NULL) {
      FILE *out = get_file_stream(fd_arg);
      ostream_t os = {
         .context = out,
         .callback = stdio_ostream_write,
      };
      verilog_printf(&os, fmt[0], argv);
      if (newline)
         fputc('\n', out);
      vpi_release_handle(fd_arg);
   }

   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static int scan_getc(scan_src_t *src)
{
   int ch;
   if (src->file != NULL)
      ch = fgetc(src->file);
   else
      ch = src->str[src->pos] ? src->str[src->pos++] : EOF;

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

static bool scan_token(scan_src_t *src, char *buf, size_t size)
{
   scan_skip_ws(src);

   size_t len = 0;
   int ch;
   while ((ch = scan_getc(src)) != EOF) {
      if (isspace_iso88591(ch)) {
         scan_ungetc(src, ch);
         break;
      }
      else if (len + 1 < size)
         buf[len++] = ch;
   }

   buf[len] = '\0';
   return len > 0;
}

static bool scan_assign(vpiHandle arg, char conv, const char *tok)
{
   s_vpi_value value = { .value = { .str = (PLI_BYTE8 *)tok } };

   switch (conv) {
   case 'd': value.format = vpiDecStrVal; break;
   case 'b': value.format = vpiBinStrVal; break;
   case 'o': value.format = vpiOctStrVal; break;
   case 'h':
   case 'x': value.format = vpiHexStrVal; break;
   case 's': value.format = vpiStringVal; break;
   case 'c':
      value.format = vpiIntVal;
      value.value.integer = (unsigned char)tok[0];
      break;
   default:
      return false;
   }

   vpi_put_value(arg, &value, NULL, vpiNoDelay);
   return !vpi_chk_error(NULL);
}

static PLI_INT32 scan_format(scan_src_t *src, const char *fmt, vpiHandle argv)
{
   int assigned = 0;

   for (const char *p = fmt; *p; p++) {
      if (isspace_iso88591(*p)) {
         scan_skip_ws(src);
         continue;
      }

      if (*p != '%') {
         const int ch = scan_getc(src);
         if (ch == EOF)
            break;
         else if (ch != *p) {
            scan_ungetc(src, ch);
            break;
         }
         continue;
      }

      p++;
      if (*p == '%') {
         const int ch = scan_getc(src);
         if (ch != '%') {
            scan_ungetc(src, ch);
            break;
         }
         continue;
      }

      while (isdigit_iso88591(*p))
         p++;

      char tok[1024];
      if (*p == 'c') {
         const int ch = scan_getc(src);
         if (ch == EOF)
            break;
         tok[0] = ch;
         tok[1] = '\0';
      }
      else if (*p == 'd' || *p == 'b' || *p == 'o' || *p == 'h'
               || *p == 'x' || *p == 's') {
         if (!scan_token(src, tok, sizeof(tok)))
            break;
      }
      else
         jit_msg(NULL, DIAG_WARN, "unknown scanf format specifier '%c'", *p);

      vpiHandle arg = vpi_scan(argv);
      if (arg == NULL)
         break;

      if (scan_assign(arg, *p, tok))
         assigned++;

      vpi_release_handle(arg);
   }

   return assigned == 0 && src->eof ? -1 : assigned;
}

static PLI_INT32 fscanf_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle fd_arg = vpi_scan(argv);
   vpiHandle fmt_arg = vpi_scan(argv);

   PLI_INT32 result = -1;
   if (fd_arg != NULL && fmt_arg != NULL) {
      FILE *f = get_file_stream(fd_arg);

      s_vpi_value fmt = { .format = vpiStringVal };
      vpi_get_value(fmt_arg, &fmt);

      scan_src_t src = { .file = f };
      result = scan_format(&src, fmt.value.str, argv);
   }

   put_int_result(result);

   if (fmt_arg != NULL) vpi_release_handle(fmt_arg);
   if (fd_arg != NULL) vpi_release_handle(fd_arg);
   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 sscanf_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle str_arg = vpi_scan(argv);
   vpiHandle fmt_arg = vpi_scan(argv);

   PLI_INT32 result = -1;
   if (str_arg != NULL && fmt_arg != NULL) {
      s_vpi_value str = { .format = vpiStringVal };
      s_vpi_value fmt = { .format = vpiStringVal };
      vpi_get_value(str_arg, &str);
      char *copy LOCAL = xstrdup(str.value.str);
      vpi_get_value(fmt_arg, &fmt);

      scan_src_t src = { .str = copy };
      result = scan_format(&src, fmt.value.str, argv);
   }

   put_int_result(result);

   if (fmt_arg != NULL) vpi_release_handle(fmt_arg);
   if (str_arg != NULL) vpi_release_handle(str_arg);
   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 fgets_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle str_arg = vpi_scan(argv);
   vpiHandle fd_arg = vpi_scan(argv);

   PLI_INT32 result = 0;
   if (str_arg != NULL && fd_arg != NULL) {
      FILE *f = get_file_stream(fd_arg);

      char *line LOCAL = NULL;
      size_t line_len = 0;
      ssize_t nread = getline(&line, &line_len, f);
      if (nread != -1) {
         result = nread;
         s_vpi_value value = {
            .format = vpiStringVal,
            .value = { .str = (PLI_BYTE8 *)line },
         };
         vpi_put_value(str_arg, &value, NULL, vpiNoDelay);
      }
   }

   put_int_result(result);

   if (fd_arg != NULL) vpi_release_handle(fd_arg);
   if (str_arg != NULL) vpi_release_handle(str_arg);
   vpi_release_handle(argv);
   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 finish_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle status = vpi_scan(argv);

   if (status != NULL) {
      PLI_INT32 val = get_int_arg(status);

      vpi_release_handle(argv);
      vpi_release_handle(status);

      notef("$finish called with status %d", val);
      jit_abort_with_status(val);
   }
   else {
      notef("$finish called");
      jit_abort();
   }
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

static bool memory_range(const char *task, const vpi_memory_t *mem,
                         vpiHandle argv, int64_t *start, int64_t *finish)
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

      if (*bounds[i] < mem->low || *bounds[i] > mem->high) {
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
                        int64_t start, int64_t finish, bool binary)
{
   const int64_t step = start > finish ? -1 : 1;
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

      vpi_put_word(mem, addr, nth, bits, bits + nwords);
      count++;

      if (++nth == mem->per_addr) {
         nth = 0;
         addr += step;
      }
   }

   // See 1800-2023 section 21.4
   const int64_t expect = (high - low + 1) * mem->per_addr;
   if (!has_addr && count < expect)
      jit_msg(NULL, DIAG_WARN, "%s: too few words in file for %s into "
              "addresses %"PRIi64" to %"PRIi64": expected %"PRIi64" but "
              "found %"PRIi64, r->name, task, start, finish, expect, count);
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

   int64_t start, finish;
   if (!memory_range(task, &mem, argv, &start, &finish)) {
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
      read_memory(&r, task, &mem, start, finish, binary);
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

static PLI_INT32 random_tf(PLI_BYTE8 *userdata)
{
   static __thread int32_t i_seed;
   INIT_ONCE(i_seed = opt_get_int(OPT_RANDOM_SEED));

   int32_t a_seed = i_seed;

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
      i_seed = a_seed;

   vpi_release_handle(call);
   return 0;
}

static PLI_INT32 clog2_tf(PLI_BYTE8 *userdata)
{
   vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
   assert(call != NULL);

   vpiHandle argv = vpi_iterate(vpiArgument, call);
   vpiHandle arg = vpi_scan(argv);
   assert(arg != NULL);

   s_vpi_value value = { .format = vpiIntVal };
   vpi_get_value(arg, &value);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   s_vpi_value result = {
      .format = vpiIntVal,
      .value = { .integer = ilog2(value.value.integer) },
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

   s_vpi_value value = { .format = vpiIntVal };
   vpi_get_value(arg, &value);

   vpi_release_handle(arg);
   vpi_release_handle(argv);

   s_vpi_value result = {
      .format = vpiRealVal,
      .value = { .real = value.value.integer },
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

static PLI_INT32 pow_tf(PLI_BYTE8 *userdata)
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
      .value = { .real = pow(lval.value.real, rval.value.real) },
   };

   vpi_put_value(call, &result, NULL, 0);

   vpi_release_handle(call);
   return 0;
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
      .calltf      = fscanf_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$sscanf",
      .sysfunctype = vpiIntFunc,
      .calltf      = sscanf_tf
   },
   {
      .type        = vpiSysFunc,
      .tfname      = "$fgets",
      .sysfunctype = vpiIntFunc,
      .calltf      = fgets_tf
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
      .tfname      = "$clog2",
      .sysfunctype = vpiIntFunc,
      .calltf      = clog2_tf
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
      { "$random", 0, 0 },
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
