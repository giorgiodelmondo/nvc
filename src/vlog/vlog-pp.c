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
#include "array.h"
#include "hash.h"
#include "ident.h"
#include "option.h"
#include "parse.h"
#include "vlog/vlog-phase.h"

#include <assert.h>
#include <string.h>
#include <stdlib.h>

typedef struct _ifdef_stack ifdef_stack_t;

#define BEGIN(s)                                         \
   EXTEND(s);                                            \
   state.start_loc = LOC_INVALID;                        \

struct _ifdef_stack {
   ifdef_stack_t *next;
   loc_t          loc;
   int            state;
   bool           cond;
};

typedef struct {
   ident_t  name;
   char    *def;
} macro_arg_t;

typedef A(macro_arg_t) arg_list_t;
typedef A(loc_t) loc_stack_t;
typedef A(ident_t) name_stack_t;

typedef struct {
   ident_t     name;
   loc_t       loc;
   text_buf_t *text;
   arg_list_t  args;
   bool        has_args;
   bool        error;
} macro_t;

typedef enum {
   PP_INITIAL, PP_C_COMMENT, PP_STRING,
} pp_mode_t;

static hash_t        *macros;
static text_buf_t    *output;
static ifdef_stack_t *ifdefs = NULL;
static bool           emit_locs;
static pp_mode_t      mode;
static parse_state_t  state;
static hash_t        *macro_args = NULL;
static loc_stack_t    macro_locs;
static name_stack_t   macro_names;    // Macros which are being expanded
static int            line_delta;     // Changed by `line
static int            arg_newlines;   // In the arguments of a macro usage
static ident_t        open_usage;     // Macro name at the end of a macro text
static char          *line_file;

extern loc_t yylloc;
extern yylval_t yylval;
extern scan_buf_t yyspan;

static void p_block_of_text(void);
static void p_expression(text_buf_t *tb);
static void p_text_macro_usage(void);

static void free_macros(void)
{
   const void *key;
   void *value;
   for (hash_iter_t it = HASH_BEGIN; hash_iter(macros, &it, &key, &value); ) {
      macro_t *m = value;
      tb_free(m->text);
      for (int i = 0; i < m->args.count; i++)
         free(m->args.items[i].def);
      ACLEAR(m->args);
      free(m);
   }

   hash_free(macros);
   macros = NULL;
}

static void undefall_macro(void)
{
   free_macros();
   macros = hash_new(64);
}

static void vlog_define_cb(const char *key, const char *value, void *ctx)
{
   macro_t *m = xcalloc(sizeof(macro_t));
   m->name = ident_new(key);
   m->loc  = LOC_INVALID;
   m->text = tb_new();

   tb_cat(m->text, value);

   hash_put(macros, m->name, m);
}

static token_t lex_identifier(scan_buf_t buf)
{
   char ch;
   while (scan_peek(buf, &ch)) {
      switch (ch) {
      case 'a'...'z':
      case 'A'...'Z':
      case '0'...'9':
      case '_':
         scan_advance(&buf);
         continue;
      default:
         goto out;
      }
   }

 out:
   return make_token(tID, buf, (yylval_t){ .span = buf });
}

static token_t lex_directive(scan_buf_t buf)
{
   char ch;
   while (scan_peek(buf, &ch)) {
      switch (ch) {
      case 'a'...'z':
      case 'A'...'Z':
      case '0'...'9':
      case '_':
         scan_advance(&buf);
         continue;
      default:
         goto out;
      }
   }

 out:
   // TODO: use a DFA here

   if (buf.len == 7 && strncmp(buf.ptr, "`define", buf.len) == 0)
      return make_token(tDEFINE, buf, (yylval_t){ .span = buf });
   if (buf.len == 6 && strncmp(buf.ptr, "`ifdef", buf.len) == 0)
      return make_token(tIFDEF, buf, (yylval_t){ .span = buf });
   if (buf.len == 7 && strncmp(buf.ptr, "`ifndef", buf.len) == 0)
      return make_token(tIFNDEF, buf, (yylval_t){ .span = buf });
   if (buf.len == 6 && strncmp(buf.ptr, "`endif", buf.len) == 0)
      return make_token(tENDIF, buf, (yylval_t){ .span = buf });
   if (buf.len == 5 && strncmp(buf.ptr, "`else", buf.len) == 0)
      return make_token(tCONDELSE, buf, (yylval_t){ .span = buf });
   if (buf.len == 6 && strncmp(buf.ptr, "`elsif", buf.len) == 0)
      return make_token(tCONDELSIF, buf, (yylval_t){ .span = buf });
   if (buf.len == 12 && strncmp(buf.ptr, "`undefineall", buf.len) == 0)
      return make_token(tUNDEFALL, buf, (yylval_t){ .span = buf });
   if (buf.len == 6 && strncmp(buf.ptr, "`undef", buf.len) == 0)
      return make_token(tUNDEF, buf, (yylval_t){ .span = buf });
   if (buf.len == 8 && strncmp(buf.ptr, "`include", buf.len) == 0)
      return make_token(tINCLUDE, buf, (yylval_t){ .span = buf });

   if (buf.len == 10 && strncmp(buf.ptr, "`timescale", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 16 && strncmp(buf.ptr, "`default_nettype", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 9 && strncmp(buf.ptr, "`resetall", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 7 && strncmp(buf.ptr, "`pragma", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 18 && strncmp(buf.ptr, "`unconnected_drive", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 20 && strncmp(buf.ptr, "`nounconnected_drive", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 15 && strncmp(buf.ptr, "`begin_keywords", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 13 && strncmp(buf.ptr, "`end_keywords", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 11 && strncmp(buf.ptr, "`celldefine", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });
   if (buf.len == 14 && strncmp(buf.ptr, "`endcelldefine", buf.len) == 0)
      return make_token(tTEXT, buf, (yylval_t){ .span = buf });

   return make_token(tMACROUSAGE, buf, (yylval_t){ .span = buf });
}

static token_t lex_escaped_identifier(token_t tok, scan_buf_t buf)
{
   // Any printable characters up to the next white space

   char ch;
   while (scan_peek(buf, &ch) && ch > ' ' && ch <= '~')
      scan_advance(&buf);

   return make_token(tok, buf, (yylval_t){ .span = buf });
}

static token_t lex_macro_escape(scan_buf_t buf)
{
   // Macro string-construction escapes (IEEE 1800-2017 22.5.1)

   char ch;
   if (!scan_next(&buf, &ch))
      return tEOF;

   switch (ch) {
   case '"':
      return make_token(tMACROQUOTE, buf, (yylval_t){ .span = buf });
   case '`':
      return make_token(tMACROJOIN, buf, (yylval_t){ .span = buf });
   case '\\':
      {
         scan_buf_t look = buf;
         char p2, p3;
         if (scan_peek(look, &p2) && p2 == '`') {
            scan_advance(&look);
            if (scan_peek(look, &p3) && p3 == '"') {
               scan_advance(&look);
               return make_token(tMACROESCQUOTE, look,
                                 (yylval_t){ .span = look });
            }
         }

         return lex_escaped_identifier(tMACROUSAGE, buf);
      }
   default:
      should_not_reach_here();
   }
}

static token_t lex_whitespace(scan_buf_t buf)
{
   char ch;
   while (scan_peek(buf, &ch)) {
      switch (ch) {
      case ' ':
      case '\t':
         scan_advance(&buf);
         continue;
      default:
         goto out;
      }
   }

 out:
   return make_token(tWHITESPACE, buf, (yylval_t){ .span = buf });
}

static token_t lex_newline(scan_buf_t buf)
{
   make_token(tNEWLINE, buf, (yylval_t){ .ch = '\n' });
   scan_next_line();
   return tNEWLINE;
}

static token_t lex_dos_newline(scan_buf_t buf)
{
   char ch;
   if (scan_peek(buf, &ch) && ch == '\n') {
      scan_advance(&buf);
      make_token(tNEWLINE, buf, (yylval_t){ .ch = '\n' });
      scan_next_line();
      return tNEWLINE;
   }

   return make_token(tTEXT, buf, (yylval_t){ .span = buf });
}

static token_t lex_continuation(scan_buf_t buf)
{
   char ch;
   if (scan_peek(buf, &ch)) {
      switch (ch) {
      case '\n':
         return make_token(tCONTINUATION, buf, (yylval_t){});
      case '\r':
         scan_advance(&buf);
         if (scan_peek(buf, &ch) && ch == '\n')
            return make_token(tCONTINUATION, buf, (yylval_t){});
         break;
      default:
         break;
      }
   }

   return make_token(tTEXT, buf, (yylval_t){ .span = buf });
}

static bool at_continuation(scan_buf_t buf)
{
   char ch;
   if (!scan_next(&buf, &ch) || ch != '\\' || !scan_next(&buf, &ch))
      return false;

   return ch == '\n' || (ch == '\r' && scan_peek(buf, &ch) && ch == '\n');
}

static token_t lex_string(scan_buf_t buf)
{
   // The mode is PP_STRING while a string continues on the next line

   mode = PP_INITIAL;

   char ch;
   while (scan_peek(buf, &ch)) {
      switch (ch) {
      case '"':
         scan_advance(&buf);
         goto out;
      case '\n':
         return make_token(tTEXT, buf, (yylval_t){ .span = buf });
      case '\\':
         if (at_continuation(buf)) {
            mode = PP_STRING;
            return make_token(tTEXT, buf, (yylval_t){ .span = buf });
         }
         scan_advance(&buf);
         if (scan_peek(buf, &ch) && ch != '\n' && ch != '\r')
            scan_advance(&buf);
         continue;
      default:
         scan_advance(&buf);
         continue;
      }
   }

 out:
   return make_token(tSTRING, buf, (yylval_t){ .span = buf });
}

static token_t lex_text(scan_buf_t buf)
{
   char ch;
   while (scan_peek(buf, &ch)) {
      switch (ch) {
      case '_':
         // Part of a number but not the start of an identifier
         if (!isalnum_iso88591(buf.ptr[buf.len - 1])
             && buf.ptr[buf.len - 1] != '_' && buf.ptr[buf.len - 1] != '?')
            goto out;
         // Fall-through
      case '0'...'9':
      case '?': case '\'':
      case '+': case '-':  case '*':
         scan_advance(&buf);
         continue;
      default:
         goto out;
      }
   }

 out:
   return make_token(tTEXT, buf, (yylval_t){ .span = buf });
}

static token_t lex_line_comment(scan_buf_t buf)
{
   char ch;
   while (scan_peek(buf, &ch)) {
      switch (ch) {
      case '\r':
      case '\n':
         goto out;
      default:
         scan_advance(&buf);
         continue;
      }
   }

 out:
   return make_token(tCOMMENT, buf, (yylval_t){ .span = buf });
}

static token_t lex_c_comment(scan_buf_t buf)
{
   assert(mode == PP_C_COMMENT);

   char last;
   if (!scan_next(&buf, &last)) {
      error_at(&yylloc, "unterminated block comment");
      return tEOF;
   }

   if (last == '\r')
      return lex_dos_newline(buf);
   else if (last == '\n')
      return lex_newline(buf);

   for (char peek; scan_peek(buf, &peek); last = peek) {
      if (last == '*' && peek == '/') {
         scan_advance(&buf);
         mode = PP_INITIAL;
         goto out;
      }
      else if (peek == '\n' || peek == '\r')
         goto out;
      else
         scan_advance(&buf);
   }

 out:
   return make_token(tCOMMENT, buf, (yylval_t){ .span = buf });
}

static token_t vlogpp_lex(void)
{
   scan_buf_t buf = get_input_buffer();

   if (mode == PP_C_COMMENT)
      return lex_c_comment(buf);

   char ch;
   if (mode == PP_STRING && scan_peek(buf, &ch) && ch != '\n' && ch != '\r'
       && !at_continuation(buf))
      return lex_string(buf);

   if (!scan_next(&buf, &ch))
      return tEOF;

   switch (ch) {
   case 'a'...'z':
   case 'A'...'Z':
   case '_':
      return lex_identifier(buf);
   case '`':
      if (scan_peek(buf, &ch)) {
         switch (ch) {
         case 'a'...'z':
         case 'A'...'Z':
         case '_':
            return lex_directive(buf);
         case '"':
         case '`':
         case '\\':
            return lex_macro_escape(buf);
         }
      }
      return lex_text(buf);
   case ' ':
   case '\t':
      return lex_whitespace(buf);
   case '(':
      return make_token(tLPAREN, buf, (yylval_t){ .ch = '(' });
   case ')':
      return make_token(tRPAREN, buf, (yylval_t){ .ch = ')' });
   case '{':
      return make_token(tLBRACE, buf, (yylval_t){ .ch = '{' });
   case '}':
      return make_token(tRBRACE, buf, (yylval_t){ .ch = '}' });
   case '[':
      return make_token(tLSQUARE, buf, (yylval_t){ .ch = '[' });
   case ']':
      return make_token(tRSQUARE, buf, (yylval_t){ .ch = ']' });
   case ',':
      return make_token(tCOMMA, buf, (yylval_t){ .ch = ',' });
   case '=':
      return make_token(tEQ, buf, (yylval_t){ .ch = '=' });
   case '/':
      if (scan_peek(buf, &ch)) {
         if (ch == '/')
            return lex_line_comment(buf);
         else if (ch == '*') {
            scan_advance(&buf);
            mode = PP_C_COMMENT;
            return make_token(tCOMMENT, buf, (yylval_t){ .span = buf });
         }
      }
      return lex_text(buf);
   case '\\':
      return lex_continuation(buf);
   case '\r':
      return lex_dos_newline(buf);
   case '\n':
      return lex_newline(buf);
   case '"':
      return lex_string(buf);
   default:
      return lex_text(buf);
   }
}

static ident_t p_identifier(void)
{
   if (consume(tID))
      return ident_new_n(state.last_lval.span.ptr, state.last_lval.span.len);
   else
      return error_marker();
}

static ident_t p_macro_identifier(void)
{
   // An identifier in a directive which is part of the text of a macro may
   // be a formal argument

   ident_t id = p_identifier();

   const char *text = macro_args ? hash_get(macro_args, id) : NULL;
   if (text == NULL)
      return id;

   while (isspace_iso88591(*text))
      text++;

   size_t len = 0;
   while (isalnum_iso88591(text[len]) || text[len] == '_')
      len++;

   return len > 0 ? ident_new_n(text, len) : id;
}

static bool at_joined_identifier(scan_buf_t buf)
{
   // Must not consume any input, see p_named_macro_usage

   char ch;
   for (int i = 0; i < 2; i++) {
      if (!scan_next(&buf, &ch) || ch != '`')
         return false;
   }

   return scan_peek(buf, &ch) && (isalnum_iso88591(ch) || ch == '_');
}

static bool at_escaped_identifier(void)
{
   // The next character is not part of the white space before it: must
   // not look at any token as the start of the name is lexed as text

   char ch, next;
   scan_buf_t buf = get_input_buffer();
   return state.tokenq_head == state.tokenq_tail
      && scan_next(&buf, &ch) && ch == '\\'
      && scan_peek(buf, &next) && next > ' ' && next <= '~';
}

static ident_t p_escaped_macro_identifier(void)
{
   // The backslash is not part of the name and the white space at the end
   // belongs to the identifier, see 1800-2023 section 5.6.1

   lex_escaped_identifier(tID, get_input_buffer());

   const scan_buf_t name = yylval.span;
   state.last_loc = yylloc;

   char ch;
   scan_buf_t buf = get_input_buffer();
   if (scan_next(&buf, &ch) && (ch == ' ' || ch == '\t'))
      make_token(tWHITESPACE, buf, (yylval_t){ .span = buf });

   return ident_new_n(name.ptr + 1, name.len - 1);
}

static void p_macro_name_space(void)
{
   // White space before the name of a macro in a directive

   char ch;
   scan_buf_t buf = get_input_buffer();
   if (state.tokenq_head != state.tokenq_tail)
      optional(tWHITESPACE);
   else if (scan_peek(buf, &ch) && (ch == ' ' || ch == '\t'))
      consume(tWHITESPACE);
}

static ident_t p_joined_macro_identifier(void)
{
   // The name in a directive which is part of the text of a macro may be
   // made of several parts such as PREFIX_``ARG

   p_macro_name_space();

   if (at_escaped_identifier())
      return p_escaped_macro_identifier();

   ident_t name = p_macro_identifier();

   while (macro_locs.count > 0 && at_joined_identifier(get_input_buffer())) {
      consume(tMACROJOIN);

      ident_t part = p_macro_identifier();
      name = ident_sprintf("%s%s", istr(name), istr(part));
   }

   return name;
}

static void p_formal_argument_space(void)
{
   // New lines and comments are allowed between the formal arguments

   for (;;) {
      const token_t tok = peek();
      switch (tok) {
      case tWHITESPACE:
         consume(tWHITESPACE);
         break;
      case tCONTINUATION:
         consume(tCONTINUATION);
         break;
      case tNEWLINE:
         consume(tNEWLINE);
         tb_append(output, '\n');
         break;
      case tCOMMENT:
         consume(tCOMMENT);
         while (mode == PP_C_COMMENT && not_at_token(tEOF)) {
            if (optional(tNEWLINE))
               tb_append(output, '\n');
            else
               consume(peek());
         }
         break;
      default:
         return;
      }
   }
}

static macro_arg_t p_formal_argument(void)
{
   // simple_identifier [ = default_text ]

   BEGIN("formal argument");

   macro_arg_t arg = {};

   p_formal_argument_space();

   arg.name = p_identifier();

   p_formal_argument_space();

   if (optional(tEQ)) {
      optional(tWHITESPACE);

      LOCAL_TEXT_BUF tb = tb_new();
      const int saved_newlines = arg_newlines;
      arg_newlines = 0;

      while (not_at_token(tCOMMA, tRPAREN))
         p_expression(tb);

      for (; arg_newlines > 0; arg_newlines--)
         tb_append(output, '\n');

      arg_newlines = saved_newlines;
      arg.def = tb_claim(tb);
   }

   return arg;
}

static void p_list_of_formal_arguments(macro_t *m)
{
   // formal_argument { , formal_argument }

   BEGIN("list of formal arguments");

   do {
      APUSH(m->args, p_formal_argument());
   } while (optional(tCOMMA));
}

static macro_t *p_text_macro_name(void)
{
   // text_macro_identifier [ ( list_of_formal_arguments ) ]

   BEGIN("text macro name");

   macro_t *m = xcalloc(sizeof(macro_t));
   m->name = p_joined_macro_identifier();
   m->loc  = state.last_loc;
   m->text = tb_new();

   if (optional(tLPAREN)) {
      m->has_args = true;
      p_list_of_formal_arguments(m);
      consume(tRPAREN);
   }

   hash_put(macros, m->name, m);
   return m;
}

static bool is_continued_comment(void)
{
   // A one line comment in the text of a macro is not part of the text
   // but the backslash at the end of it continues the definition, see
   // 1800-2023 section 22.5.1

   const scan_buf_t span = state.last_lval.span;
   return mode != PP_C_COMMENT && span.len > 2 && span.ptr[1] == '/'
      && span.ptr[span.len - 1] == '\\';
}

static void p_text_macro_definition(void)
{
   // `define text_macro_name macro_text

   BEGIN("text macro definition");

   consume(tDEFINE);

   macro_t *m = p_text_macro_name();

   optional(tWHITESPACE);

   bool in_block_comment = false;
   while (in_block_comment || not_at_token(tNEWLINE)) {
      token_t tok = peek();
      switch (tok) {
      case tID:
         if (macro_args != NULL) {
            // Definition in the text of another macro
            const char *rep = hash_get(macro_args, p_identifier());
            if (rep != NULL)
               tb_cat(m->text, rep);
            else
               tb_catn(m->text, state.last_lval.span.ptr,
                       state.last_lval.span.len);
            break;
         }
         // Fall-through
      case tTEXT:
      case tWHITESPACE:
      case tMACROUSAGE:
      case tSTRING:
      case tMACROQUOTE:
      case tMACROESCQUOTE:
      case tMACROJOIN:
      case tDEFINE:
      case tUNDEF:
      case tUNDEFALL:
      case tINCLUDE:
      case tIFDEF:
      case tIFNDEF:
      case tCONDELSIF:
      case tCONDELSE:
      case tENDIF:
         consume(tok);
         tb_catn(m->text, state.last_lval.span.ptr, state.last_lval.span.len);
         break;
      case tLPAREN:
      case tRPAREN:
      case tLBRACE:
      case tRBRACE:
      case tLSQUARE:
      case tRSQUARE:
      case tCOMMA:
      case tEQ:
         consume(tok);
         tb_append(m->text, state.last_lval.ch);
         break;
      case tCONTINUATION:
         consume(tok);
         consume(tNEWLINE);
         if (mode != PP_STRING)
            tb_append(m->text, '\n');
         tb_append(output, '\n');
         break;
      case tCOMMENT:
         consume(tok);
         if (in_block_comment || mode == PP_C_COMMENT) {
            tb_catn(m->text, state.last_lval.span.ptr,
                    state.last_lval.span.len);
            in_block_comment = mode == PP_C_COMMENT;
         }
         else if (is_continued_comment()) {
            consume(tNEWLINE);
            tb_append(m->text, '\n');
            tb_append(output, '\n');
         }
         break;
      case tNEWLINE:
         assert(in_block_comment);
         consume(tok);
         tb_append(m->text, '\n');
         tb_append(output, '\n');
         break;
      default:
         one_of(tTEXT, tWHITESPACE, tMACROUSAGE);
         break;
      }
   }

   if (peek() == tEOF)
      return;   // At the end of the file or the text of another macro

   consume(tNEWLINE);
   tb_append(output, '\n');
}

static void p_inactive_text_macro_definition(void)
{
   consume(tDEFINE);

   for (;;) {
      const token_t tok = peek();
      switch (tok) {
      case tEOF:
         return;
      case tCONTINUATION:
         consume(tok);
         consume(tNEWLINE);
         tb_append(output, '\n');
         break;
      case tNEWLINE:
         consume(tok);
         tb_append(output, '\n');
         if (mode != PP_C_COMMENT)
            return;
         break;
      case tCOMMENT:
         consume(tok);
         if (is_continued_comment()) {
            consume(tNEWLINE);
            tb_append(output, '\n');
         }
         break;
      default:
         consume(tok);
         break;
      }
   }
}

static void p_inactive_include_directive(void)
{
   consume(tINCLUDE);

   while (not_at_token(tEOF, tNEWLINE))
      consume(peek());

   if (optional(tNEWLINE))
      tb_append(output, '\n');
}

static bool p_argument_space(text_buf_t *tb)
{
   // Comments and new lines between the tokens of an argument are the
   // same as white space

   switch (peek()) {
   case tNEWLINE:
      consume(tNEWLINE);
      arg_newlines++;
      break;
   case tCOMMENT:
      consume(tCOMMENT);
      while (mode == PP_C_COMMENT && not_at_token(tEOF)) {
         const token_t tok = peek();
         consume(tok);
         arg_newlines += tok == tNEWLINE;
      }
      break;
   default:
      return false;
   }

   optional(tWHITESPACE);

   const size_t len = tb_len(tb);
   if (len > 0 && tb_get(tb)[len - 1] != ' ')
      tb_append(tb, ' ');

   return true;
}

static void p_expression(text_buf_t *tb)
{
   BEGIN("expression");

   // 1800-2023 section 22.5.1: Actual arguments and defaults shall not
   // contain comma or right parenthesis characters outside matched
   // pairs of left and right parentheses (), square brackets [], braces
   // {}, double quotes " ", triple quotes """ """, or an escaped
   // identifier.

   if (p_argument_space(tb))
      return;
   else if (peek() == tCONTINUATION) {
      // The parts of a string on several lines are joined
      consume(tCONTINUATION);
      consume(tNEWLINE);
      arg_newlines++;
      return;
   }

   switch (one_of(tTEXT, tLPAREN, tLBRACE, tLSQUARE, tWHITESPACE, tID,
                  tSTRING, tMACROUSAGE, tCOMMA, tEQ, tMACROQUOTE,
                  tMACROESCQUOTE, tMACROJOIN)) {
   case tTEXT:
   case tWHITESPACE:
   case tID:
   case tSTRING:
   case tMACROUSAGE:
   case tMACROQUOTE:
   case tMACROESCQUOTE:
   case tMACROJOIN:
      tb_catn(tb, state.last_lval.span.ptr, state.last_lval.span.len);
      break;
   case tCOMMA:
      tb_append(tb, ',');
      break;
   case tEQ:
      tb_append(tb, '=');
      break;
   case tLPAREN:
      tb_append(tb, '(');
      while (not_at_token(tRPAREN))
         p_expression(tb);
      consume(tRPAREN);
      tb_append(tb, ')');
      break;
   case tLBRACE:
      tb_append(tb, '{');
      while (not_at_token(tRBRACE))
         p_expression(tb);
      consume(tRBRACE);
      tb_append(tb, '}');
      break;
   case tLSQUARE:
      tb_append(tb, '[');
      while (not_at_token(tRSQUARE))
         p_expression(tb);
      consume(tRSQUARE);
      tb_append(tb, ']');
      break;
   }

   if (optional(tWHITESPACE))
      tb_catn(tb, state.last_lval.span.ptr, state.last_lval.span.len);
}

static void p_actual_argument(macro_t *m, int pos)
{
   // expression

   BEGIN("actual argument");

   optional(tWHITESPACE);

   LOCAL_TEXT_BUF tb = tb_new();

   while (not_at_token(tCOMMA, tRPAREN))
      p_expression(tb);

   if (pos >= m->args.count)
      return;

   char *buf;
   if (tb_len(tb) == 0 && m->args.items[pos].def != NULL)
      buf = xstrdup(m->args.items[pos].def);
   else {
      buf = tb_claim(tb);

      // White space around the argument is not part of it, but it ends an
      // escaped identifier
      size_t len = strlen(buf);
      while (len > 0 && isspace_iso88591(buf[len - 1]))
         len--;

      size_t start = len;
      while (start > 0 && !isspace_iso88591(buf[start - 1]))
         start--;

      if (buf[len] != '\0' && memchr(buf + start, '\\', len - start) == NULL)
         buf[len] = '\0';
   }

   hash_put(macro_args, m->args.items[pos].name, buf);
}

static void expand_actual_arguments(macro_t *m, hash_t *args, hash_t *outer)
{
   // An argument may contain the arguments of the macro which this usage
   // is part of and usages of other macros

   text_buf_t *saved_output = output;
   hash_t *saved_args = macro_args;
   const bool saved_emit_locs = emit_locs;

   macro_args = outer;
   emit_locs = false;

   for (int i = 0; i < m->args.count; i++) {
      ident_t name = m->args.items[i].name;
      char *text = hash_get(args, name);
      if (text == NULL || (outer == NULL && strchr(text, '`') == NULL))
         continue;

      LOCAL_TEXT_BUF tb = output = tb_new();

      APUSH(macro_locs, state.last_loc);
      push_buffer(text, strlen(text), FILE_INVALID);

      while (not_at_token(tEOF))
         p_block_of_text();

      consume(tEOF);

      pop_buffer();
      APOP(macro_locs);

      if (open_usage != NULL) {
         error_at(&state.last_loc, "macro %pQ requires arguments", open_usage);
         open_usage = NULL;
      }

      hash_put(args, name, tb_claim(tb));
      free(text);
   }

   output = saved_output;
   macro_args = saved_args;
   emit_locs = saved_emit_locs;
}

static const loc_t *source_loc(void)
{
   // The location of a token in a macro is that of the outermost usage

   if (loc_invalid_p(&yylloc) && macro_locs.count > 0)
      return &(macro_locs.items[0]);
   else
      return &yylloc;
}

static void p_line_compiler_directive(void)
{
   // `line number " filename " level

   BEGIN("line compiler directive");

   const int here = yylloc.first_line;

   LOCAL_TEXT_BUF tb = tb_new();
   while (not_at_token(tNEWLINE, tEOF)) {
      const token_t tok = peek();
      consume(tok);

      switch (tok) {
      case tTEXT:
      case tID:
      case tWHITESPACE:
      case tSTRING:
         tb_catn(tb, state.last_lval.span.ptr, state.last_lval.span.len);
         break;
      default:
         break;
      }
   }

   int number, level, pos = 0;
   if (sscanf(tb_get(tb), " %d \"%*[^\"]\" %d%n", &number, &level, &pos) != 2
       || pos == 0 || number < 1 || level < 0 || level > 2) {
      error_at(&yylloc, "expected a line number, a file name and a level "
               "after `line");
      return;
   }

   const char *begin = strchr(tb_get(tb), '"');
   const char *end = strchr(begin + 1, '"');

   // The number is that of the line after the directive
   free(line_file);
   line_file = xstrndup(begin + 1, end - begin - 1);
   line_delta = number - here - 1;
}

static void p_list_of_actual_arguments(macro_t *m)
{
   // actual_argument { , actual_argument }

   BEGIN("list of actual arguments");

   int pos = 0;
   do {
      p_actual_argument(m, pos++);
   } while (optional(tCOMMA));

   if (pos < m->args.count && !m->error) {
      for (int i = pos; i < m->args.count; i++) {
         if (m->args.items[i].def != NULL) {
            char *copy = xstrdup(m->args.items[i].def);
            hash_put(macro_args, m->args.items[i].name, copy);
         }
         else {
            error_at(&state.last_loc, "macro %pQ is missing argument %pQ "
                     "with no default value", m->name, m->args.items[i].name);
            m->error = true;
            break;
         }
      }
   }
   else if (pos != m->args.count && !m->error) {
      bool has_def = false;
      for (int i = pos; i < m->args.count; i++)
         has_def |= (m->args.items[i].def != NULL);

      error_at(&state.last_loc, "macro %pQ requires %s %d arguments, "
               "%d were given", m->name, has_def ? "at most" : "exactly",
               m->args.count, pos);
      m->error = true;
   }
}

static void p_named_macro_usage(ident_t name);

static void p_text_macro_usage(void)
{
   // `text_macro_identifier [ ( list_of_actual_arguments ) ]

   BEGIN("text macro usage");

   consume(tMACROUSAGE);

   scan_buf_t span = state.last_lval.span;

   if (span.len == 9 && strncmp(span.ptr, "`__LINE__", span.len) == 0) {
      tb_printf(output, "%d", source_loc()->first_line + line_delta);
      return;
   }

   if (span.len == 9 && strncmp(span.ptr, "`__FILE__", span.len) == 0) {
      tb_printf(output, "\"%s\"", line_file ?: loc_file_str(source_loc()));
      return;
   }

   if (span.len == 5 && strncmp(span.ptr, "`line", span.len) == 0) {
      p_line_compiler_directive();
      return;
   }

   const int skip = span.len > 2 && span.ptr[1] == '\\' ? 2 : 1;
   ident_t name = ident_new_n(span.ptr + skip, span.len - skip);

   if (macro_args != NULL && hash_get(macros, name) == NULL) {
      // The name of the macro may be an argument of the enclosing macro
      const char *text = hash_get(macro_args, name);
      while (text != NULL && isspace_iso88591(*text))
         text++;

      size_t len = 0;
      while (text != NULL && (isalnum_iso88591(text[len]) || text[len] == '_'))
         len++;

      if (len > 0)
         name = ident_new_n(text, len);
   }

   // The name may also be made of several parts such as `begin_``ARG
   while (macro_locs.count > 0 && hash_get(macros, name) == NULL
          && at_joined_identifier(get_input_buffer())) {
      consume(tMACROJOIN);

      ident_t part = p_macro_identifier();
      name = ident_sprintf("%s%s", istr(name), istr(part));
   }

   p_named_macro_usage(name);

   if (open_usage != NULL && macro_locs.count == 0) {
      error_at(&state.last_loc, "macro %pQ requires arguments", open_usage);
      open_usage = NULL;
   }
}

static void p_named_macro_usage(ident_t name)
{
   const int saved_newlines = arg_newlines;
   arg_newlines = 0;

   macro_t *m = hash_get(macros, name);
   if (m == NULL) {
      warn_at(&yylloc, "macro %pQ undefined", name);

      // Prevent further warnings for this macro name
      macro_t *dummy = xcalloc(sizeof(macro_t));
      dummy->name = name;
      dummy->loc  = LOC_INVALID;
      dummy->text = tb_new();
      dummy->error = true;

      hash_put(macros, name, (m = dummy));
   }

   for (int i = 0; i < macro_names.count; i++) {
      if (macro_names.items[i] == name) {
         // See 1800-2023 section 22.5.1
         error_at(&macro_locs.items[0], "the text of macro %pQ uses the macro "
                  "itself", name);
         arg_newlines = saved_newlines;
         return;
      }
   }

   hash_t *old_args = macro_args;
   loc_t loc = state.last_loc;

   if (!m->has_args)
      macro_args = NULL;
   else {
      // Do not use optional() here as we must not consume any more of
      // the input buffer until after the macro is expanded if there are
      // no arguments
      scan_buf_t buf = get_input_buffer();

      bool has_args = false, at_end = true;
      char peek;
      while (scan_peek(buf, &peek)) {
         if (peek == ' ' || peek == '\t')
            scan_advance(&buf);   // Skip over whitespace
         else if (peek == '(') {
            has_args = true;
            break;
         }
         else {
            at_end = false;
            break;
         }
      }

      if (!has_args && at_end && macro_locs.count > 0) {
         // The arguments may follow the usage of the enclosing macro
         open_usage = name;
         arg_newlines = saved_newlines;
         return;
      }

      if (has_args) {
         optional(tWHITESPACE);
         consume(tLPAREN);
         macro_args = hash_new(16);
         p_list_of_actual_arguments(m);
         consume(tRPAREN);
         loc = state.last_loc;   // Changed by the expansion of the arguments
         expand_actual_arguments(m, macro_args, old_args);
      }
      else {
         error_at(&state.last_loc, "macro %pQ requires arguments", m->name);
         m->error = true;
         macro_args = NULL;
      }
   }

   // Only emit location tracking when the macro starts at a token
   // boundary.  If the last character output was not whitespace or a
   // newline, the macro is expanding in the middle of a token (e.g.
   // 32'd`MACRO) and inserting directives would break the token.
   const size_t outlen = tb_len(output);
   const char last = outlen > 0 ? tb_get(output)[outlen - 1] : '\0';
   const bool at_boundary = last == '\0' || last == ' '
      || last == '\t' || last == '\n';
   if (loc_invalid_p(&loc) && macro_locs.count > 0)
      loc = ATOP(macro_locs);

   const bool emit_loc = emit_locs && at_boundary && !loc_invalid_p(&loc);

   if (emit_loc)
      tb_printf(output, "\n`__nvc_push \"`%pi\",%d:%d,%d\n", name,
                loc.first_line, loc.first_column, loc.column_delta);

   APUSH(macro_locs, loc);
   APUSH(macro_names, name);
   push_buffer(tb_get(m->text), tb_len(m->text), FILE_INVALID);

   while (not_at_token(tEOF))
      p_block_of_text();

   consume(tEOF);

   if (macro_args != NULL) {
      const void *key;
      void *value;
      for (hash_iter_t it = HASH_BEGIN;
           hash_iter(macro_args, &it, &key, &value); )
         free(value);
      hash_free(macro_args);
   }

   macro_args = old_args;

   pop_buffer();
   APOP(macro_locs);
   APOP(macro_names);

   if (emit_loc)
      tb_printf(output, "\n`__nvc_pop\n");

   // Keep the line numbers of the text after the usage
   if (macro_locs.count == 0) {
      for (; arg_newlines > 0; arg_newlines--)
         tb_append(output, '\n');
   }

   arg_newlines = saved_newlines;

   if (open_usage != NULL) {
      name = open_usage;
      open_usage = NULL;
      p_named_macro_usage(name);
   }
}

static char *p_include_macro(const loc_t *loc)
{
   // `include text_macro_usage

   text_buf_t *saved_output = output;
   const bool saved_emit_locs = emit_locs;

   LOCAL_TEXT_BUF tb = output = tb_new();
   emit_locs = false;

   p_text_macro_usage();

   output = saved_output;
   emit_locs = saved_emit_locs;

   const char *begin = tb_get(tb), *end = begin + tb_len(tb);
   while (begin < end && isspace_iso88591(*begin))
      begin++;
   while (end > begin && isspace_iso88591(end[-1]))
      end--;

   if (end - begin < 3 || *begin != '"' || end[-1] != '"') {
      parse_error(loc, "the text of the macro after `include must be a file "
                  "name in quotes");
      return NULL;
   }

   return xstrndup(begin + 1, end - begin - 2);
}

static bool p_ifdef_condition(void)
{
   // text_macro_identifier | ( ifdef_macro_expression )

   BEGIN("ifdef condition");

   p_macro_name_space();

   if (at_escaped_identifier())
      return hash_get(macros, p_escaped_macro_identifier()) != NULL;

   bool cond = true;
   switch (peek()) {
   case tID:
      {
         ident_t id = p_joined_macro_identifier();
         cond = hash_get(macros, id) != NULL;
      }
      break;
   case tLPAREN:
      consume(tLPAREN);
      fatal_at(&state.last_loc, "sorry, macro expressions are not yet "
               "supported");
   default:
      one_of(tID, tLPAREN);
   }

   return cond;
}

static void p_conditional_compilation_directive(void)
{
   // ifdef_or_ifndef ifdef_condition block_of_text
   //   { `elsif ifdef_condition block_of_text }
   //   [ `else block_of_text ]
   //   `endif

   BEGIN("conditional compilation directive");

   const token_t tok = one_of(tIFDEF, tIFNDEF);

   bool matched = false;

   {
      const bool cond = p_ifdef_condition() ^ (tok == tIFNDEF);

      ifdef_stack_t ifdef = {
         .next = ifdefs,
         .loc  = state.last_loc,
         .cond = cond && (ifdefs ? ifdefs->cond : true),
      };
      ifdefs = &ifdef;

      while (not_at_token(tCONDELSIF, tCONDELSE, tENDIF))
         p_block_of_text();

      matched |= cond;

      ifdefs = ifdef.next;
   }

   while (optional(tCONDELSIF)) {
      const bool cond = p_ifdef_condition() && !matched;

      ifdef_stack_t ifdef = {
         .next = ifdefs,
         .loc  = state.last_loc,
         .cond = cond && (ifdefs ? ifdefs->cond : true),
      };
      ifdefs = &ifdef;

      while (not_at_token(tCONDELSIF, tCONDELSE, tENDIF))
         p_block_of_text();

      matched |= ifdef.cond;

      ifdefs = ifdef.next;
   }

   if (optional(tCONDELSE)) {
      ifdef_stack_t ifdef = {
         .next = ifdefs,
         .loc  = state.last_loc,
         .cond = !matched && (ifdefs ? ifdefs->cond : true),
      };
      ifdefs = &ifdef;

      while (not_at_token(tENDIF))
         p_block_of_text();

      ifdefs = ifdef.next;
   }

   consume(tENDIF);
}

static void p_include_compiler_directive(void)
{
   // `include " filename " | `include < filename >

   BEGIN("include compiler directive");

   consume(tINCLUDE);

   optional(tWHITESPACE);

   loc_t loc = LOC_INVALID;
   char *file_name;
   switch (peek()) {
   case tSTRING:
      consume(tSTRING);
      file_name = xstrndup(state.last_lval.span.ptr + 1,
                           state.last_lval.span.len - 2);
      break;
   case tMACROUSAGE:
      loc = yylloc;
      if ((file_name = p_include_macro(&loc)) == NULL)
         return;
      break;
   case tERROR:
      // Already printed an error
      drop_token(&state);
      return;
   default:
      expect(tSTRING);
      return;
   }

   if (loc_invalid_p(&loc))
      loc = state.last_loc;

   // A comment may continue on the next lines
   int newlines = 0;
   bool saw_newline = false;
   while (!saw_newline && not_at_token(tEOF)) {
      const token_t tok = peek();
      consume(tok);

      switch (tok) {
      case tNEWLINE:
         if (mode == PP_C_COMMENT)
            newlines++;
         else
            saw_newline = true;
         break;
      case tCOMMENT:
      case tWHITESPACE:
         break;
      default:
         parse_error(&state.last_loc, "only white space or a comment "
                     "may appear on the same line as an `include directive");
         drop_tokens_until(&state, tNEWLINE);
         saw_newline = true;
         break;
      }
   }

   if (ifdefs != NULL && !ifdefs->cond) {
      free(file_name);
      return;
   }

   if (emit_locs)
      tb_printf(output, "\n`__nvc_push \"%s\",%d:%d,%d\n", file_name,
                loc.first_line, loc.first_column, loc.column_delta);

   push_file(file_name, &loc);

   free(file_name);

   const int saved_delta = line_delta;
   char *saved_file = line_file;

   line_delta = 0;
   line_file = NULL;

   while (not_at_token(tEOF))
      p_block_of_text();

   consume(tEOF);

   pop_buffer();

   free(line_file);
   line_delta = saved_delta;
   line_file = saved_file;

   if (emit_locs)
      tb_printf(output, "\n`__nvc_pop\n");

   for (; newlines > 0; newlines--)
      tb_append(output, '\n');
}

static void p_undef_compiler_directive(void)
{
   // `undef text_macro_identifier

   BEGIN("undef compiler directive");

   consume(tUNDEF);

   ident_t id = p_joined_macro_identifier();

   hash_delete(macros, id);
}

static void p_block_of_text(void)
{
   BEGIN("block of text");

   const token_t tok = peek();
   switch (tok) {
   case tDEFINE:
      if (ifdefs == NULL || ifdefs->cond)
         p_text_macro_definition();
      else
         p_inactive_text_macro_definition();
      break;
   case tMACROUSAGE:
      if (ifdefs == NULL || ifdefs->cond)
         p_text_macro_usage();
      else
         consume(tMACROUSAGE);
      break;
   case tIFDEF:
   case tIFNDEF:
      p_conditional_compilation_directive();
      break;
   case tINCLUDE:
      if (ifdefs == NULL || ifdefs->cond)
         p_include_compiler_directive();
      else
         p_inactive_include_directive();
      break;
   case tUNDEF:
      if (ifdefs == NULL || ifdefs->cond)
         p_undef_compiler_directive();
      else
         consume(tUNDEF);
      break;
   case tUNDEFALL:
      consume(tUNDEFALL);
      if (ifdefs == NULL || ifdefs->cond)
         undefall_macro();
      break;
   case tID:
      if (macro_args != NULL && (ifdefs == NULL || ifdefs->cond)) {
         ident_t name = p_identifier();
         const char *rep = hash_get(macro_args, name);
         if (rep != NULL)
            tb_cat(output, rep);
         else
            tb_catn(output, state.last_lval.span.ptr, state.last_lval.span.len);
         break;
      }
      // Fall-through
   case tTEXT:
   case tWHITESPACE:
   case tCOMMENT:
   case tSTRING:
      consume(tok);
      if (ifdefs == NULL || ifdefs->cond)
         tb_catn(output, state.last_lval.span.ptr, state.last_lval.span.len);
      break;
   case tNEWLINE:
      consume(tNEWLINE);
      tb_append(output, '\n');
      break;
   case tCONTINUATION:
      consume(tCONTINUATION);
      consume(tNEWLINE);
      if (ifdefs == NULL || ifdefs->cond)
         tb_cat(output, "\\\n");
      else
         tb_append(output, '\n');
      break;
   case tLPAREN:
   case tRPAREN:
   case tLBRACE:
   case tRBRACE:
   case tLSQUARE:
   case tRSQUARE:
   case tCOMMA:
   case tEQ:
      consume(tok);
      if (ifdefs == NULL || ifdefs->cond)
         tb_append(output, state.last_lval.ch);
      break;
   case tMACROQUOTE:
      consume(tMACROQUOTE);
      if (ifdefs == NULL || ifdefs->cond)
         tb_append(output, '"');
      break;
   case tMACROESCQUOTE:
      consume(tMACROESCQUOTE);
      if (ifdefs == NULL || ifdefs->cond)
         tb_cat(output, "\\\"");
      break;
   case tMACROJOIN:
      consume(tMACROJOIN);
      break;
   default:
      one_of(tDEFINE, tMACROUSAGE, tIFDEF, tIFNDEF, tINCLUDE, tTEXT,
             tWHITESPACE);
      break;
   }
}

static void p_source_text(void)
{
   BEGIN("source text");

   while (not_at_token(tEOF))
      p_block_of_text();
}

void vlog_preprocess(text_buf_t *tb, bool precise)
{
   if (macros == NULL) {
      macros = hash_new(64);
      pp_defines_iter(vlog_define_cb, NULL);
   }
   else
      assert(opt_get_int(OPT_SINGLE_UNIT));

   assert(output == NULL);
   output = tb;

   assert(ifdefs == NULL);
   assert(macro_args == NULL);
   assert(macro_locs.count == 0);

   emit_locs = precise;
   mode = PP_INITIAL;

   state.n_correct = RECOVER_THRESH;
   state.tokenq_head = state.tokenq_tail = 0;
   state.lex_fn = vlogpp_lex;

   p_source_text();

   assert(ifdefs == NULL);
   assert(macro_args == NULL);
   assert(macro_locs.count == 0);
   output = NULL;

   free(line_file);
   line_file = NULL;
   line_delta = 0;

   if (!opt_get_int(OPT_SINGLE_UNIT))
      free_macros();
}
