//
//  Copyright (C) 2026  Nick Gasson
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
#include "common.h"
#include "ident.h"
#include "rt/model.h"
#include "tcl/tcl-cond.h"
#include "tcl/tcl-priv.h"
#include "tree.h"
#include "type.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
   NODE_AND,
   NODE_OR,
   NODE_NOT,
   NODE_COMPARE,
   NODE_TRUTH,
   NODE_EVENT,
} node_kind_t;

typedef enum {
   OP_EQ,
   OP_NEQ,
   OP_LT,
   OP_LEQ,
   OP_GT,
   OP_GEQ,
} compare_op_t;

typedef enum {
   WORD_NAME,      // Object, number or enumeration literal
   WORD_CHAR,      // '1'
   WORD_STRING,    // "0101"
   WORD_BASED,     // X"A5"
   WORD_SIZED,     // 8'hA5
} word_kind_t;

typedef enum {
   CLASS_INT,
   CLASS_ENUM,     // Position of a literal that is not a bit
   CLASS_REAL,
   CLASS_BITS,
   CLASS_TEXT,
} value_class_t;

typedef struct {
   word_kind_t    kind;
   char          *word;
   char          *unit;
   // Set when the condition is bound to the objects of a model
   bool           isobject;
   value_class_t  class;
   bool           issigned;
   cond_object_t  obj;
   const char    *map;       // Characters for the values of an element
   unsigned       width;
   int64_t        ival;
   double         rval;
   char          *text;
} operand_t;

struct _cond {
   node_kind_t   kind;
   compare_op_t  op;
   cond_t       *left;
   cond_t       *right;
   operand_t     args[2];
};

typedef struct {
   tcl_shell_t *sh;
   const char  *text;
   const char  *ptr;
} parser_t;

typedef struct {
   tcl_shell_t       *sh;
   cond_resolve_fn_t  fn;
   void              *ctx;
} binder_t;

static const char std_logic_map[] = "UX01ZWLH-";
static const char bit_map[] = "01";
static const char vlog_map[] = "01zx";

static cond_t *parse_or(parser_t *p);

static void free_object(operand_t *a)
{
   free(a->obj.digits);
   free(a->text);
   a->obj.digits = a->text = NULL;
}

void cond_free(cond_t *c)
{
   if (c == NULL)
      return;

   cond_free(c->left);
   cond_free(c->right);

   for (int i = 0; i < ARRAY_LEN(c->args); i++) {
      free_object(&(c->args[i]));
      free(c->args[i].word);
      free(c->args[i].unit);
   }

   free(c);
}

static void skip_space(parser_t *p)
{
   while (isspace_iso88591(*p->ptr)) p->ptr++;
}

static cond_t *parse_error(parser_t *p)
{
   if (*p->ptr == '\0')
      tcl_error(p->sh, "unexpected end of condition '%s'", p->text);
   else
      tcl_error(p->sh, "syntax error in condition at '%s'", p->ptr);

   return NULL;
}

static bool is_word_char(char ch)
{
   return isalnum_iso88591(ch) || (ch != '\0' && strchr("_/.#$@", ch));
}

static bool is_keyword(const char *str, size_t len)
{
   return (len == 3 && strncasecmp(str, "and", 3) == 0)
      || (len == 2 && strncasecmp(str, "or", 2) == 0)
      || (len == 3 && strncasecmp(str, "not", 3) == 0);
}

static bool scan_keyword(parser_t *p, const char *word, const char *sym)
{
   skip_space(p);

   const size_t wlen = strlen(word), slen = strlen(sym);
   if (strncmp(p->ptr, sym, slen) == 0 && strncmp(p->ptr, "!=", 2) != 0) {
      p->ptr += slen;
      return true;
   }
   else if (strncasecmp(p->ptr, word, wlen) == 0
            && !is_word_char(p->ptr[wlen])) {
      p->ptr += wlen;
      return true;
   }

   return false;
}

const char *scan_extended_name(const char *str)
{
   // End of the extended identifier in VHDL that starts here or NULL if
   // there is none, such as for an escaped identifier in Verilog
   assert(*str == '\\');

   for (const char *p = str + 1; *p != '\0'; p++) {
      if (*p != '\\')
         continue;
      else if (p[1] == '\\')
         p++;
      else if (p[1] == '\0' || strchr(" \t\r\n/.()[]'=<>!&|", p[1]) != NULL)
         return p + 1;
   }

   return NULL;
}

static const char *scan_name(const char *ptr)
{
   // Indexes in parentheses belong to the name

   const char *start = ptr;
   if (*ptr == '-' || *ptr == '+')
      ptr++;

   for (;;) {
      if (*ptr == '/' && ptr[1] == '=')
         break;
      else if (*ptr == '\\') {
         const char *end = scan_extended_name(ptr);
         if (end == NULL)
            end = ptr + strcspn(ptr, " \t\r\n");

         // More of the name may follow the space after an identifier
         ptr = end + strspn(end, " \t\r\n");
         if (ptr > end && *ptr != '[' && *ptr != '.'
             && (*ptr != '/' || ptr[1] == '='))
            return end;
      }
      else if (is_word_char(*ptr))
         ptr++;
      else if ((*ptr == '-' || *ptr == '+') && isdigit_iso88591(*start)
               && (ptr[-1] == 'e' || ptr[-1] == 'E')
               && isdigit_iso88591(ptr[1]))
         ptr++;   // Exponent
      else if ((*ptr == '(' || *ptr == '[') && ptr > start
               && !is_keyword(start, ptr - start)) {
         const char *end = strchr(ptr, *ptr == '(' ? ')' : ']');
         if (end == NULL)
            break;
         ptr = end + 1;
      }
      else
         break;
   }

   return ptr;
}

static bool parse_operand(parser_t *p, operand_t *a)
{
   skip_space(p);

   const char *start = p->ptr;

   if (*start == '"') {
      const char *end = strchr(start + 1, '"');
      if (end == NULL)
         return parse_error(p);

      a->kind = WORD_STRING;
      a->word = xstrndup(start + 1, end - start - 1);
      p->ptr = end + 1;
      return true;
   }
   else if (*start == '\'' && start[1] != '\0' && start[2] == '\'') {
      a->kind = WORD_CHAR;
      a->word = xstrndup(start, 3);
      p->ptr += 3;
      return true;
   }

   const char *end = scan_name(start);

   if (*end == '\'' && strspn(start, "0123456789") == end - start) {
      // Verilog number such as 8'hA5
      const char *tail = end + 1;
      while (isalnum_iso88591(*tail) || *tail == '_' || *tail == '?')
         tail++;

      if (tail == end + 1)
         return parse_error(p);

      a->kind = WORD_SIZED;
      a->word = xstrndup(start, tail - start);
      p->ptr = tail;
      return true;
   }
   else if (end == start || is_keyword(start, end - start))
      return parse_error(p);
   else if (*end == '"' && end == start + 1) {
      const char *tail = strchr(end + 1, '"');
      if (tail == NULL)
         return parse_error(p);

      a->kind = WORD_BASED;
      a->word = xstrndup(start, tail - start);
      p->ptr = tail + 1;
      return true;
   }

   a->kind = WORD_NAME;
   a->word = xstrndup(start, end - start);
   p->ptr = end;

   if (isdigit_iso88591(*start) || *start == '-' || *start == '+') {
      // May be followed by a time unit
      skip_space(p);
      size_t len = 0;
      while (isalpha_iso88591(p->ptr[len])) len++;

      if (len > 0 && !is_keyword(p->ptr, len)) {
         a->unit = xstrndup(p->ptr, len);
         p->ptr += len;
      }
   }

   return true;
}

static bool scan_compare(parser_t *p, compare_op_t *op)
{
   static const struct {
      const char   *str;
      compare_op_t  op;
   } table[] = {
      { "==", OP_EQ },
      { "!=", OP_NEQ },
      { "/=", OP_NEQ },
      { "<=", OP_LEQ },
      { ">=", OP_GEQ },
      { "=",  OP_EQ },
      { "<",  OP_LT },
      { ">",  OP_GT },
   };

   skip_space(p);

   for (int i = 0; i < ARRAY_LEN(table); i++) {
      const size_t len = strlen(table[i].str);
      if (strncmp(p->ptr, table[i].str, len) == 0) {
         p->ptr += len;
         *op = table[i].op;
         return true;
      }
   }

   return false;
}

static cond_t *parse_primary(parser_t *p)
{
   if (scan_keyword(p, "not", "!")) {
      cond_t *arg = parse_primary(p);
      if (arg == NULL)
         return NULL;

      cond_t *c = xcalloc(sizeof(cond_t));
      c->kind = NODE_NOT;
      c->left = arg;
      return c;
   }
   else if (*p->ptr == '(') {
      p->ptr++;

      cond_t *c = parse_or(p);
      if (c == NULL)
         return NULL;

      skip_space(p);

      if (*p->ptr != ')') {
         cond_free(c);
         return parse_error(p);
      }

      p->ptr++;
      return c;
   }

   cond_t *c = xcalloc(sizeof(cond_t));
   c->kind = NODE_TRUTH;

   if (!parse_operand(p, &(c->args[0])))
      goto failed;

   if (c->args[0].kind != WORD_NAME || c->args[0].unit != NULL) {
      tcl_error(p->sh, "expected the name of an object before '%s'", p->ptr);
      goto failed;
   }

   skip_space(p);

   if (strncasecmp(p->ptr, "'event", 6) == 0 && !is_word_char(p->ptr[6])) {
      p->ptr += 6;
      c->kind = NODE_EVENT;
   }
   else if (scan_compare(p, &c->op)) {
      c->kind = NODE_COMPARE;
      if (!parse_operand(p, &(c->args[1])))
         goto failed;
   }

   return c;

 failed:
   cond_free(c);
   return NULL;
}

static cond_t *parse_binary(parser_t *p, node_kind_t kind, cond_t *left,
                            cond_t *right)
{
   if (right == NULL) {
      cond_free(left);
      return NULL;
   }

   cond_t *c = xcalloc(sizeof(cond_t));
   c->kind  = kind;
   c->left  = left;
   c->right = right;
   return c;
}

static cond_t *parse_and(parser_t *p)
{
   cond_t *c = parse_primary(p);
   while (c != NULL && scan_keyword(p, "and", "&&"))
      c = parse_binary(p, NODE_AND, c, parse_primary(p));

   return c;
}

static cond_t *parse_or(parser_t *p)
{
   cond_t *c = parse_and(p);
   while (c != NULL && scan_keyword(p, "or", "||"))
      c = parse_binary(p, NODE_OR, c, parse_and(p));

   return c;
}

cond_t *cond_parse(tcl_shell_t *sh, const char *text)
{
   parser_t p = { .sh = sh, .text = text, .ptr = text };

   cond_t *c = parse_or(&p);
   if (c == NULL)
      return NULL;

   skip_space(&p);

   if (*p.ptr != '\0') {
      cond_free(c);
      return parse_error(&p);
   }

   return c;
}

static const char *element_map(type_t type)
{
   // Characters of the literals if the elements are bits
   if (!type_is_enum(type))
      return NULL;

   switch (is_well_known(type_ident(type_base_recur(type)))) {
   case W_STD_BIT:     return bit_map;
   case W_IEEE_LOGIC:
   case W_IEEE_ULOGIC: return std_logic_map;
   default:            return NULL;
   }
}

static bool is_signed_type(type_t type)
{
   const char *name = istr(type_ident(type_base_recur(type)));
   const char *tail = strrchr(name, '.') ?: name;
   return strncmp(name, "IEEE.", 5) == 0
      && (strcmp(tail, ".SIGNED") == 0
          || strcmp(tail, ".UNRESOLVED_SIGNED") == 0);
}

static bool bind_object(binder_t *b, operand_t *a)
{
   if (!(*b->fn)(b->sh, a->word, &(a->obj), b->ctx))
      return false;

   a->isobject = true;
   a->width = a->obj.width;

   type_t type = a->obj.type;

   switch (a->obj.storage) {
   case COND_REAL:
      a->class = CLASS_REAL;
      a->rval = a->obj.real;
      return true;
   case COND_DIGITS:
      a->text = xstrdup(a->obj.digits);
      a->width = strlen(a->text);
      break;
   default:
      break;
   }

   if (type == NULL) {
      a->class = CLASS_BITS;
      a->map = vlog_map;
      a->issigned = a->obj.vtype != NULL && vlog_is_signed(a->obj.vtype);
      return true;
   }
   else if (type_is_real(type)) {
      a->class = CLASS_REAL;
      return true;
   }
   else if (type_is_integer(type) || type_is_physical(type)) {
      int64_t low, high;
      type_t base = type_base_recur(type);
      a->class = CLASS_INT;
      a->issigned =
         !folded_bounds(type_dim(base, 0), &low, &high) || low < 0;
      return true;
   }
   else if (type_is_enum(type)) {
      a->map = element_map(type);
      a->class = a->map != NULL ? CLASS_BITS : CLASS_ENUM;
      return true;
   }
   else if (type_is_array(type) && dimension_of(type) == 1) {
      type_t elem = type_elem(type);
      if ((a->map = element_map(elem)) != NULL) {
         a->class = CLASS_BITS;
         a->issigned = is_signed_type(type);
         return true;
      }
      else if (type_is_enum(elem)
               && is_well_known(type_ident(type_base_recur(elem)))
               == W_STD_CHAR) {
         a->class = CLASS_TEXT;
         return true;
      }
   }

   tcl_error(b->sh, "cannot use '%s' of type %s in a condition", a->word,
             type_pp(type));
   return false;
}

static bool bad_literal(binder_t *b, const operand_t *a, const operand_t *to)
{
   const char *first = a->kind == WORD_STRING ? "\"" : "";
   const char *last = a->kind == WORD_BASED ? "\"" : first;
   tcl_error(b->sh, "cannot compare '%s' with %s%s%s", to->word, first,
             a->word, last);
   return false;
}

static bool bind_bits(binder_t *b, operand_t *a, const operand_t *to,
                      const char *str, bool exact)
{
   // Value given as the characters of a vector

   const size_t len = strlen(str);
   if (exact && len != to->width) {
      tcl_error(b->sh, "'%s' has %u elements but the value %s has %u",
                to->word, to->width, a->word, (unsigned)len);
      return false;
   }

   a->class = CLASS_BITS;
   a->issigned = to->issigned;
   a->width = len;
   a->map = to->map;
   a->text = xstrdup(str);

   for (char *p = a->text; *p; p++) {
      if (to->map == vlog_map)
         *p = tolower_iso88591(*p);
      else
         *p = toupper_iso88591(*p);

      if (strchr(to->map, *p) == NULL)
         return bad_literal(b, a, to);
   }

   return true;
}

static int digit_value(char ch)
{
   if (isdigit_iso88591(ch))
      return ch - '0';
   else if (ch >= 'a' && ch <= 'f')
      return ch - 'a' + 10;
   else if (ch >= 'A' && ch <= 'F')
      return ch - 'A' + 10;
   else
      return -1;
}

static bool expand_digits(const char *str, char base, text_buf_t *tb)
{
   int bits;
   switch (base) {
   case 'x': case 'X': case 'h': case 'H': bits = 4; break;
   case 'o': case 'O': bits = 3; break;
   case 'b': case 'B': bits = 1; break;
   default: return false;
   }

   for (; *str; str++) {
      if (*str == '_')
         continue;

      const int digit = digit_value(*str);
      if (digit >= (1 << bits))
         return false;

      for (int i = bits - 1; i >= 0; i--) {
         if (digit >= 0)
            tb_append(tb, '0' + ((digit >> i) & 1));
         else
            tb_append(tb, *str == '?' ? 'z' : *str);
      }
   }

   return tb_len(tb) > 0;
}

static bool bind_sized(binder_t *b, operand_t *a, const operand_t *to)
{
   const char *base = strchr(a->word, '\'') + 1;
   bool issigned = false;
   if (*base == 's' || *base == 'S') {
      issigned = true;
      base++;
   }

   LOCAL_TEXT_BUF tb = tb_new();

   if (*base == 'd' || *base == 'D') {
      char *eptr;
      errno = 0;
      uint64_t value = strtoull(base + 1, &eptr, 10);
      if (!isdigit_iso88591(base[1]) || *eptr != '\0' || errno != 0)
         return bad_literal(b, a, to);

      for (int i = 63; i >= 0; i--)
         tb_append(tb, '0' + ((value >> i) & 1));
   }
   else if (*base == '\0' || !expand_digits(base + 1, *base, tb))
      return bad_literal(b, a, to);

   // Extend or truncate to the given width
   const char *digits = tb_get(tb);
   const int have = tb_len(tb);
   int width = isdigit_iso88591(*a->word) ? atoi(a->word) : 32;
   if (width <= 0 || width > 65536)
      return bad_literal(b, a, to);

   LOCAL_TEXT_BUF full = tb_new();
   for (int i = have; i < width; i++) {
      const char first = *digits;
      tb_append(full, first == '0' || first == '1' ? '0' : first);
   }
   tb_cat(full, digits + MAX(0, have - width));

   if (!bind_bits(b, a, to, tb_get(full), false))
      return false;

   if (width != to->width)
      a->issigned = issigned;

   return true;
}

static bool bind_number(binder_t *b, operand_t *a, const operand_t *to)
{
   // Decimal number with or without a unit

   char *eptr;
   errno = 0;
   const long long ival = strtoll(a->word, &eptr, 10);
   const bool isint = *eptr == '\0' && errno == 0;
   const double rval = isint ? ival : strtod(a->word, &eptr);
   if (*eptr != '\0' || eptr == a->word)
      return false;

   const char first = a->word[strspn(a->word, "+-")];
   if (!isdigit_iso88591(first) && first != '.')
      return false;   // Name such as INF

   a->ival = ival;
   a->rval = rval;
   a->class = isint ? CLASS_INT : CLASS_REAL;
   a->issigned = true;
   return true;
}

static bool bind_physical(binder_t *b, operand_t *a, const operand_t *to)
{
   type_t type = to->obj.type;
   if (!to->isobject || type == NULL || !type_is_physical(type))
      return bad_literal(b, a, to);

   // Units are defined as multiples of earlier ones
   type_t base = type_base_recur(type);
   const int nunits = type_units(base);
   for (int i = 0; i < nunits; i++) {
      tree_t u = type_unit(base, i);
      ident_t name = tree_ident(u);
      if (ident_len(name) != strlen(a->unit)
          || strcasecmp(istr(name), a->unit) != 0)
         continue;

      const int64_t mult = i == 0 ? 1 : assume_int(tree_value(u));
      if (a->class == CLASS_INT) {
         if (a->ival > INT64_MAX / mult || a->ival < INT64_MIN / mult)
            break;
         a->ival *= mult;
      }
      else {
         const double scaled = a->rval * mult;
         if (scaled > INT64_MAX / 2 || scaled < INT64_MIN / 2)
            break;
         a->ival = scaled < 0 ? scaled - 0.5 : scaled + 0.5;
         a->class = CLASS_INT;
      }
      return true;
   }

   tcl_error(b->sh, "invalid value %s %s for '%s'", a->word, a->unit,
             to->word);
   return false;
}

static bool bind_enum(operand_t *a, const operand_t *to)
{
   // Literal of the enumeration type of the other operand

   if (to->class == CLASS_ENUM) {
      type_t base = type_base_recur(to->obj.type);
      const int nlits = type_enum_literals(base);
      for (int i = 0; i < nlits; i++) {
         const char *name = istr(tree_ident(type_enum_literal(base, i)));
         if (a->kind == WORD_CHAR ? strcmp(name, a->word) == 0
             : strcasecmp(name, a->word) == 0) {
            a->class = CLASS_ENUM;
            a->ival = i;
            return true;
         }
      }
   }
   else if (to->obj.vtype != NULL && vlog_kind(to->obj.vtype) == V_ENUM_DECL) {
      vlog_node_t v = to->obj.vtype;
      const int ndecls = vlog_decls(v);
      for (int i = 0; i < ndecls; i++) {
         vlog_node_t d = vlog_decl(v, i);
         if (strcmp(istr(vlog_ident(d)), a->word) == 0 && vlog_has_value(d)) {
            int64_t value;
            if (!vlog_get_const(vlog_value(d), &value))
               return false;

            a->class = CLASS_INT;
            a->issigned = true;
            a->ival = value;
            return true;
         }
      }
   }

   return false;
}

static bool bind_literal(binder_t *b, operand_t *a, const operand_t *to)
{
   switch (a->kind) {
   case WORD_CHAR:
      if (to->class == CLASS_BITS) {
         const char str[] = { a->word[1], '\0' };
         return bind_bits(b, a, to, str, true);
      }
      else if (bind_enum(a, to))
         return true;
      else
         return bad_literal(b, a, to);

   case WORD_STRING:
      if (to->class == CLASS_BITS)
         return bind_bits(b, a, to, a->word, true);
      else if (to->class != CLASS_TEXT)
         return bad_literal(b, a, to);

      a->class = CLASS_TEXT;
      a->text = xstrdup(a->word);
      a->width = strlen(a->text);
      return true;

   case WORD_BASED:
      {
         LOCAL_TEXT_BUF tb = tb_new();
         if (to->class != CLASS_BITS
             || !expand_digits(a->word + 2, *a->word, tb))
            return bad_literal(b, a, to);

         return bind_bits(b, a, to, tb_get(tb), true);
      }

   case WORD_SIZED:
      if (to->class != CLASS_BITS)
         return bad_literal(b, a, to);

      return bind_sized(b, a, to);

   case WORD_NAME:
      break;
   }

   if (to->class == CLASS_BITS && a->unit == NULL
       && strlen(a->word) == to->width) {
      // One digit for each element
      const char *chars = to->map == vlog_map ? "01xzXZ" : "UX01ZWLHuxzwlh";
      if (strspn(a->word, chars) == to->width
          && (to->width > 1 || isdigit_iso88591(*a->word)))
         return bind_bits(b, a, to, a->word, true);
   }

   if (bind_enum(a, to))
      return true;
   else if (bind_number(b, a, to)) {
      type_t type = to->obj.type;
      const bool physical = type != NULL && type_is_physical(type);
      if (a->unit != NULL)
         return bind_physical(b, a, to);
      else if (physical && (a->class != CLASS_INT || a->ival != 0)) {
         tcl_error(b->sh, "the value %s for '%s' has no unit", a->word,
                   to->word);
         return false;
      }
      return true;
   }
   else if (bind_object(b, a))
      return true;
   else if (strpbrk(a->word, "/(.") == NULL)
      tcl_error(b->sh, "'%s' is neither an object nor a value of '%s'",
                a->word, to->word);

   return false;
}

static bool bind_compare(binder_t *b, cond_t *c)
{
   operand_t *l = &(c->args[0]), *r = &(c->args[1]);

   if (!bind_literal(b, r, l))
      return false;

   bool valid;
   switch (l->class) {
   case CLASS_INT:
   case CLASS_REAL:
      valid = r->class == CLASS_INT || r->class == CLASS_REAL
         || (r->class == CLASS_BITS && l->class == CLASS_INT);
      break;
   case CLASS_BITS:
      valid = r->class == CLASS_INT || r->class == CLASS_BITS;
      break;
   case CLASS_ENUM:
      valid = r->class == CLASS_ENUM
         && (!r->isobject || type_eq(type_base_recur(l->obj.type),
                                     type_base_recur(r->obj.type)));
      break;
   default:
      valid = r->class == l->class;
      break;
   }

   return valid || bad_literal(b, r, l);
}

bool cond_bind(tcl_shell_t *sh, cond_t *c, cond_resolve_fn_t fn, void *ctx)
{
   // Find the objects in the present model, may be called again to use
   // those of another one

   binder_t b = { .sh = sh, .fn = fn, .ctx = ctx };

   switch (c->kind) {
   case NODE_AND:
   case NODE_OR:
      return cond_bind(sh, c->left, fn, ctx)
         && cond_bind(sh, c->right, fn, ctx);
   case NODE_NOT:
      return cond_bind(sh, c->left, fn, ctx);
   default:
      break;
   }

   for (int i = 0; i < ARRAY_LEN(c->args); i++) {
      operand_t *a = &(c->args[i]);
      free_object(a);
      *a = (operand_t){ .kind = a->kind, .word = a->word, .unit = a->unit };
   }

   operand_t *a = &(c->args[0]);
   if (!bind_object(&b, a))
      return false;

   switch (c->kind) {
   case NODE_COMPARE:
      return bind_compare(&b, c);
   case NODE_EVENT:
      if (a->obj.signal == NULL) {
         tcl_error(sh, "'%s' is not a signal", a->word);
         return false;
      }
      return true;
   default:
      if (a->class == CLASS_ENUM
          && type_eq(type_base_recur(a->obj.type), std_type(NULL, STD_BOOLEAN)))
         return true;
      else if (a->class == CLASS_ENUM || a->class == CLASS_TEXT) {
         tcl_error(sh, "'%s' is not true or false, compare it with a value",
                   a->word);
         return false;
      }
      return true;
   }
}

bool cond_has_event(const cond_t *c)
{
   switch (c->kind) {
   case NODE_AND:
   case NODE_OR:
      return cond_has_event(c->left) || cond_has_event(c->right);
   case NODE_NOT:
      return cond_has_event(c->left);
   default:
      return c->kind == NODE_EVENT;
   }
}

static const void *operand_data(const operand_t *a)
{
   return a->obj.indirect ? *(void *const *)a->obj.ptr : a->obj.ptr;
}

static int64_t eval_int(const operand_t *a)
{
   if (!a->isobject)
      return a->ival;

   const void *data = operand_data(a);
   const bool issigned = a->class == CLASS_INT && a->issigned;
   switch (a->obj.size) {
   case 1: return issigned ? *(int8_t *)data : *(uint8_t *)data;
   case 2: return issigned ? *(int16_t *)data : *(uint16_t *)data;
   case 4: return issigned ? *(int32_t *)data : *(uint32_t *)data;
   default: return *(int64_t *)data;
   }
}

static double eval_real(const operand_t *a)
{
   if (a->class != CLASS_REAL)
      return eval_int(a);
   else if (!a->isobject || a->obj.storage == COND_REAL)
      return a->rval;
   else
      return *(double *)operand_data(a);
}

static char eval_char(const operand_t *a, const void *data, unsigned pos)
{
   if (a->text != NULL)
      return a->text[pos];

   switch (a->obj.storage) {
   case COND_TWOSTATE:
      return '0' + ((*(uint64_t *)data >> (a->width - pos - 1)) & 1);
   case COND_FOURSTATE:
      {
         const uint64_t *bits = data;
         const int shift = a->width - pos - 1;
         return vlog_map[((bits[0] >> shift) & 1)
                         | ((bits[1] >> shift) & 1) << 1];
      }
   default:
      {
         const uint8_t value = ((const uint8_t *)data)[pos];
         return a->map == vlog_map ? vlog_map[value & 3]
            : a->map != NULL ? a->map[value] : value;
      }
   }
}

static int eval_bit(const operand_t *a, const void *data, unsigned pos)
{
   // Two's complement extended without limit, negative if not 0 or 1

   if (a->class == CLASS_INT) {
      const int64_t ival = eval_int(a);
      return pos < 64 ? (ival >> pos) & 1 : ival < 0;
   }

   if (pos >= a->width) {
      if (!a->issigned || a->width == 0)
         return 0;
      pos = a->width - 1;
   }

   switch (eval_char(a, data, a->width - pos - 1)) {
   case '0': case 'L': return 0;
   case '1': case 'H': return 1;
   default: return -1;
   }
}

static bool eval_order(compare_op_t op, int order)
{
   switch (op) {
   case OP_EQ:  return order == 0;
   case OP_NEQ: return order != 0;
   case OP_LT:  return order < 0;
   case OP_LEQ: return order <= 0;
   case OP_GT:  return order > 0;
   case OP_GEQ: return order >= 0;
   default: should_not_reach_here();
   }
}

static bool eval_bits(compare_op_t op, const operand_t *l, const operand_t *r)
{
   const void *ldata = l->text ? NULL : operand_data(l);
   const void *rdata = r->text || !r->isobject ? NULL : operand_data(r);

   if (op <= OP_NEQ && l->class == r->class && l->width == r->width) {
      // All values of an element are different
      for (unsigned i = 0; i < l->width; i++) {
         const char lch = eval_char(l, ldata, i), rch = eval_char(r, rdata, i);
         if (lch != rch && (l->map == r->map || toupper_iso88591(lch)
                            != toupper_iso88591(rch)))
            return op == OP_NEQ;
      }

      return op == OP_EQ;
   }

   // Compare as numbers
   const unsigned lwidth = l->class == CLASS_INT ? 64 : l->width;
   const unsigned rwidth = r->class == CLASS_INT ? 64 : r->width;
   const unsigned msb = MAX(lwidth, rwidth);
   int order = 0;
   for (int i = msb; i >= 0; i--) {
      const int lbit = eval_bit(l, ldata, i), rbit = eval_bit(r, rdata, i);
      if (lbit < 0 || rbit < 0)
         return op == OP_NEQ;
      else if (order == 0 && lbit != rbit)
         order = (lbit < rbit) != (i == msb) ? -1 : 1;
   }

   return eval_order(op, order);
}

static bool eval_compare(const cond_t *c)
{
   const operand_t *l = &(c->args[0]), *r = &(c->args[1]);

   if (l->class == CLASS_BITS || r->class == CLASS_BITS)
      return eval_bits(c->op, l, r);
   else if (l->class == CLASS_REAL || r->class == CLASS_REAL) {
      const double lval = eval_real(l), rval = eval_real(r);
      return eval_order(c->op, lval < rval ? -1 : lval > rval);
   }
   else if (l->class == CLASS_TEXT) {
      const void *rdata = r->isobject ? operand_data(r) : r->text;
      const int cmp = memcmp(operand_data(l), rdata, MIN(l->width, r->width));
      return eval_order(c->op, cmp ?: (int)l->width - (int)r->width);
   }
   else {
      const int64_t lval = eval_int(l), rval = eval_int(r);
      return eval_order(c->op, lval < rval ? -1 : lval > rval);
   }
}

static bool eval_truth(const operand_t *a)
{
   switch (a->class) {
   case CLASS_REAL:
      return eval_real(a) != 0;
   case CLASS_BITS:
      {
         const void *data = a->text ? NULL : operand_data(a);
         bool result = false;
         for (unsigned i = 0; i < a->width; i++) {
            const int bit = eval_bit(a, data, i);
            if (bit < 0)
               return false;
            result |= bit;
         }
         return result;
      }
   default:
      return eval_int(a) != 0;
   }
}

bool cond_eval(const cond_t *c, rt_model_t *m, bool events)
{
   switch (c->kind) {
   case NODE_AND:
      return cond_eval(c->left, m, events) && cond_eval(c->right, m, events);
   case NODE_OR:
      return cond_eval(c->left, m, events) || cond_eval(c->right, m, events);
   case NODE_NOT:
      return !cond_eval(c->left, m, events);
   case NODE_COMPARE:
      return eval_compare(c);
   case NODE_TRUTH:
      return eval_truth(&(c->args[0]));
   case NODE_EVENT:
      {
         const cond_object_t *obj = &(c->args[0].obj);
         return events
            && model_signal_event(m, obj->signal, obj->offset, obj->width);
      }
   default:
      should_not_reach_here();
   }
}
