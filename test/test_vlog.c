//
//  Copyright (C) 2022-2026 Nick Gasson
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

#include "test_util.h"
#include "common.h"
#include "ident.h"
#include "lib.h"
#include "object.h"
#include "option.h"
#include "phase.h"
#include "prim.h"
#include "rt/model.h"
#include "scan.h"
#include "test_mir.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-phase.h"
#include "vlog/vlog-util.h"
#include "vpi/vpi-model.h"

#include <inttypes.h>
#include <stdlib.h>

static vlog_node_t do_parse_only(vlog_kind_t kind)
{
   vlog_node_t v = vlog_parse();
   ck_assert_ptr_nonnull(v);
   ck_assert_vlog_kind(v, kind);
   lib_put_vlog(lib_work(), v);
   return v;
}

static vlog_node_t do_parse_check(vlog_kind_t kind)
{
   const int base_errors = error_count();
   vlog_node_t v = do_parse_only(kind);
   ck_assert_int_eq(error_count(), base_errors);
   vlog_check(v);
   return v;
}

static vlog_node_t do_parse_check_fold(vlog_kind_t kind)
{
   const int base_errors = error_count();
   vlog_node_t v = do_parse_check(kind);
   ck_assert_int_eq(error_count(), base_errors);
   vlog_simp(v);
   vlog_fold(v, get_mir(), get_jit());
   return v;
}

START_TEST(test_dff)
{
   input_from_file(TESTDIR "/vlog/dff.v");

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);
   fail_unless(vlog_stmts(m) == 1);
   fail_unless(vlog_ports(m) == 4);
   fail_unless(vlog_decls(m) == 4);

   vlog_node_t p0 = vlog_port(m, 0);
   fail_unless(vlog_kind(p0) == V_REF);
   fail_unless(vlog_ident(p0) == ident_new("d"));

   vlog_node_t p1 = vlog_port(m, 1);
   fail_unless(vlog_kind(p1) == V_REF);
   fail_unless(vlog_ident(p1) == ident_new("clk"));

   vlog_node_t p3 = vlog_port(m, 3);
   fail_unless(vlog_kind(p3) == V_REF);
   fail_unless(vlog_ident(p3) == ident_new("q"));

   vlog_node_t d0 = vlog_decl(m, 0);
   fail_unless(vlog_kind(d0) == V_PORT_DECL);
   fail_unless(vlog_subkind(d0) == V_PORT_INPUT);
   fail_unless(vlog_ident(d0) == ident_new("d"));
   fail_unless(vlog_ident2(d0) == ident_new("D"));

   vlog_node_t d1 = vlog_decl(m, 1);
   fail_unless(vlog_kind(d1) == V_PORT_DECL);
   fail_unless(vlog_subkind(d1) == V_PORT_INPUT);
   fail_unless(vlog_ident(d1) == ident_new("clk"));
   fail_unless(vlog_ident2(d1) == ident_new("CLK"));

   vlog_node_t d3 = vlog_decl(m, 3);
   fail_unless(vlog_kind(d3) == V_PORT_DECL);
   fail_unless(vlog_subkind(d3) == V_PORT_OUTPUT);
   fail_unless(vlog_ident(d3) == ident_new("q"));
   fail_unless(vlog_ident2(d3) == ident_new("Q"));

   vlog_node_t a = vlog_stmt(m, 0);
   fail_unless(vlog_kind(a) == V_ALWAYS);
   fail_unless(vlog_stmts(a) == 1);

   vlog_node_t e = vlog_stmt(a, 0);
   fail_unless(vlog_kind(e) == V_TIMING);
   fail_unless(vlog_stmts(e) == 1);

   vlog_node_t ctrl = vlog_value(e);
   fail_unless(vlog_kind(ctrl) == V_EVENT_CONTROL);
   fail_unless(vlog_params(ctrl) == 1);

   vlog_node_t v = vlog_param(ctrl, 0);
   fail_unless(vlog_kind(v) == V_EVENT);
   fail_unless(vlog_subkind(v) == V_EVENT_POSEDGE);

   vlog_node_t clk = vlog_value(v);
   fail_unless(vlog_kind(clk) == V_REF);
   fail_unless(vlog_ident(clk) == ident_new("clk"));

   vlog_node_t s = vlog_stmt(e, 0);
   fail_unless(vlog_kind(s) == V_NBASSIGN);

   vlog_node_t t = vlog_target(s);
   fail_unless(vlog_kind(t) == V_REF);
   fail_unless(vlog_ident(t) == ident_new("q"));

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_simple_sem)
{
   const error_t expect[] = {
      {  7, "duplicate declaration of 'x'" },
      { 13, "no visible declaration for 'qq'" },
      { 13, "no visible declaration for 'dd'" },
      { 20, "'q' cannot be assigned in a procedural block" },
      { -1, NULL }
   };
   expect_errors(expect);

   input_from_file(TESTDIR "/vlog/simple_sem.v");

   for (int i = 0; i < 3; i++)
      do_parse_only(V_MODULE);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_ports1)
{
   input_from_file(TESTDIR "/vlog/ports1.v");

   const error_t expect[] = {
      {  4, "duplicate declaration of 'y'" },
      {  0, "duplicate declaration" },
      {  0, "'y' was previously declared here" },
      { 11, "no visible declaration for 'y'" },
      { 19, "duplicate declaration of 'x'" },
      { 22, "duplicate declaration of 'y'" },
      { 41, "'o' does not appear in module port list" },
      { 45, "'i1' does not appear in module port list" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 8; i++) {
      vlog_node_t m = vlog_parse();
      fail_if(m == NULL);
      fail_unless(vlog_kind(m) == V_MODULE);
   }

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_ports2)
{
   input_from_file(TESTDIR "/vlog/ports2.v");

   const error_t expect[] = {
      {  5, "'o3' cannot be assigned in a procedural block" },
      { 17, "inconsistent dimensions for 'y'" },
      { 21, "missing port declaration for 'zz'" },
      { 29, "input port 'i0' has a driver inside the module and is treated as "
        "an inout port" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 6; i++)
      do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_parse1)
{
   input_from_file(TESTDIR "/vlog/parse1.v");

   set_default_keywords(VLOG_1800_2023);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);
   ck_assert_int_eq(vlog_stmts(m), 45);
   ck_assert_int_eq(vlog_ports(m), 0);
   ck_assert_int_eq(vlog_decls(m), 39);

   vlog_node_t x = vlog_decl(m, 0);
   fail_unless(vlog_kind(x) == V_NET_DECL);
   fail_unless(vlog_ranges(x) == 0);
   fail_unless(vlog_subkind(x) == V_NET_WIRE);

   vlog_node_t xdt = vlog_type(x);
   fail_unless(vlog_kind(xdt) == V_DATA_TYPE);
   fail_unless(vlog_subkind(xdt) == DT_IMPLICIT);
   fail_unless(vlog_ranges(xdt) == 1);

   vlog_node_t xd0 = vlog_range(xdt, 0);
   fail_unless(vlog_kind(xd0) == V_DIMENSION);
   fail_unless(vlog_subkind(xd0) == V_DIM_PACKED);

   vlog_node_t s1 = vlog_stmt(m, 1);
   fail_unless(vlog_kind(s1) == V_ALWAYS);
   fail_unless(vlog_stmts(s1) == 1);

   vlog_node_t s1s0 = vlog_stmt(s1, 0);
   fail_unless(vlog_kind(s1s0) == V_SEQ_BLOCK);
   fail_unless(vlog_ident(s1s0) == ident_new("foo"));

   vlog_node_t s1s0s0 = vlog_stmt(s1s0, 0);
   fail_unless(vlog_kind(s1s0s0) == V_SYS_TCALL);
   fail_unless(vlog_ident(s1s0s0) == ident_new("$display"));
   fail_unless(vlog_params(s1s0s0) == 1);

   vlog_node_t hello = vlog_param(s1s0s0, 0);
   fail_unless(vlog_kind(hello) == V_STRING);

   number_t n1 = vlog_number(hello);
   ck_assert_int_eq(number_byte(n1, 0), 'o');
   ck_assert_int_eq(number_byte(n1, 1), 'l');
   ck_assert_int_eq(number_byte(n1, 2), 'l');
   ck_assert_int_eq(number_byte(n1, 3), 'e');
   ck_assert_int_eq(number_byte(n1, 4), 'h');

   vlog_node_t s1s0s1 = vlog_stmt(s1s0, 1);
   fail_unless(vlog_kind(s1s0s1) == V_SYS_TCALL);
   fail_unless(vlog_ident(s1s0s1) == ident_new("$finish"));

   vlog_node_t s1s0s2 = vlog_stmt(s1s0, 2);
   fail_unless(vlog_kind(s1s0s2) == V_IF);
   fail_unless(vlog_conds(s1s0s2) == 1);

   vlog_node_t s1s0s3 = vlog_stmt(s1s0, 3);
   fail_unless(vlog_kind(s1s0s3) == V_IF);
   fail_unless(vlog_conds(s1s0s3) == 1);

   vlog_node_t s1s0s4 = vlog_stmt(s1s0, 4);
   fail_unless(vlog_kind(s1s0s4) == V_IF);
   fail_unless(vlog_conds(s1s0s4) == 3);

   vlog_node_t s2 = vlog_stmt(m, 2);
   fail_unless(vlog_kind(s2) == V_ASSIGN);

   vlog_node_t s2or = vlog_value(s2);
   fail_unless(vlog_kind(s2or) == V_BINARY);
   fail_unless(vlog_subkind(s2or) == V_BINARY_OR);

   vlog_node_t s1s0s5 = vlog_stmt(s1s0, 5);
   fail_unless(vlog_kind(s1s0s5) == V_BASSIGN);

   vlog_node_t s3 = vlog_stmt(m, 3);
   fail_unless(vlog_kind(s3) == V_GATE_INST);
   ck_assert_int_eq(vlog_subkind(s3), V_GATE_PULLDOWN);
   ck_assert_int_eq(vlog_params(s3), 1);
   fail_unless(vlog_ident(s3) == ident_new("p1"));
   fail_unless(vlog_kind(vlog_target(s3)) == V_REF);

   vlog_node_t s4 = vlog_stmt(m, 4);
   fail_unless(vlog_kind(s4) == V_GATE_INST);
   ck_assert_int_eq(vlog_subkind(s4), V_GATE_PULLDOWN);
   ck_assert_int_eq(vlog_params(s4), 1);
   fail_unless(vlog_ident(s4) == ident_new("p2"));
   fail_unless(vlog_kind(vlog_target(s4)) == V_REF);

   vlog_node_t s5 = vlog_stmt(m, 5);
   fail_unless(vlog_kind(s5) == V_GATE_INST);
   ck_assert_int_eq(vlog_subkind(s5), V_GATE_PULLUP);
   ck_assert_int_eq(vlog_params(s5), 1);
   fail_unless(vlog_ident(s5) == ident_new("p3"));
   fail_unless(vlog_kind(vlog_target(s5)) == V_REF);

   vlog_node_t s6 = vlog_stmt(m, 6);
   fail_unless(vlog_kind(s6) == V_GATE_INST);
   ck_assert_int_eq(vlog_subkind(s6), V_GATE_PULLUP);
   ck_assert_int_eq(vlog_params(s6), 1);
   fail_unless(vlog_ident(s6) == ident_new("p4"));
   fail_unless(vlog_kind(vlog_target(s6)) == V_REF);

   vlog_node_t s7 = vlog_stmt(m, 7);
   fail_unless(vlog_kind(s7) == V_GATE_INST);
   ck_assert_int_eq(vlog_subkind(s7), V_GATE_PULLUP);
   ck_assert_int_eq(vlog_params(s7), 1);
   fail_unless(vlog_has_ident(s7));
   fail_unless(vlog_kind(vlog_target(s7)) == V_REF);

   vlog_node_t s8 = vlog_stmt(m, 8);
   fail_unless(vlog_kind(s8) == V_ALWAYS);

   vlog_node_t s8ctrl = vlog_value(vlog_stmt(s8, 0));
   fail_unless(vlog_kind(s8ctrl) == V_EVENT_CONTROL);
   fail_unless(vlog_params(s8ctrl) == 3);

   vlog_node_t s9 = vlog_stmt(m, 9);
   fail_unless(vlog_kind(s9) == V_INITIAL);
   vlog_node_t s9b = vlog_stmt(s9, 0);
   fail_unless(vlog_kind(s9b) == V_SEQ_BLOCK);
   fail_unless(vlog_kind(vlog_stmt(s9b, 0)) == V_WHILE);
   fail_unless(vlog_kind(vlog_stmt(s9b, 1)) == V_REPEAT);
   fail_unless(vlog_kind(vlog_stmt(s9b, 2)) == V_DO_WHILE);

   vlog_node_t d15 = vlog_decl(m, 15);
   fail_unless(vlog_kind(d15) == V_LOCALPARAM);

   vlog_node_t d17 = vlog_decl(m, 17);
   fail_unless(vlog_kind(d17) == V_VAR_DECL);
   ck_assert_int_eq(vlog_ranges(d17), 1);
   fail_unless(vlog_subkind(vlog_range(d17, 0)) == V_DIM_UNPACKED);

   vlog_node_t d20 = vlog_decl(m, 20);
   fail_unless(vlog_kind(d20) == V_VAR_DECL);
   vlog_node_t d20t = vlog_type(d20);
   fail_unless(vlog_subkind(d20t) == DT_EVENT);

   vlog_node_t s10 = vlog_stmt(m, 16);
   fail_unless(vlog_kind(s10) == V_ALWAYS);
   fail_unless(vlog_subkind(s10) == V_ALWAYS_COMB);

   vlog_node_t s11 = vlog_stmt(m, 17);
   fail_unless(vlog_kind(s11) == V_ALWAYS);
   fail_unless(vlog_subkind(s11) == V_ALWAYS_FF);

   vlog_node_t s12 = vlog_stmt(m, 18);
   fail_unless(vlog_kind(s12) == V_ALWAYS);
   fail_unless(vlog_subkind(s12) == V_ALWAYS_LATCH);

   vlog_node_t s19 = vlog_stmt(m, 19);
   fail_unless(vlog_kind(s19) == V_ALWAYS);
   vlog_node_t s19b = vlog_stmt(s19, 0);
   vlog_node_t et = vlog_stmt(s19b, 0);
   fail_unless(vlog_kind(et) == V_EVENT_TRIGGER);

   vlog_node_t d28 = vlog_decl(m, 28);
   fail_unless(vlog_kind(d28) == V_NET_DECL);
   fail_unless(vlog_ident(d28) == ident_new("wire[x]net;"));

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_number1)
{
   number_t x = number_new("1'b1", NULL);
   ck_assert_int_eq(x.common.tag, TAG_BIGNUM);
   fail_unless(number_is_defined(x));
   fail_if(number_signed(x));
   ck_assert_int_eq(number_width(x), 1);
   ck_assert_int_eq(number_integer(x), 1);

   number_t y = number_new("5'b101", NULL);
   ck_assert_int_eq(y.common.tag, TAG_BIGNUM);
   fail_unless(number_is_defined(y));
   fail_if(number_signed(y));
   ck_assert_int_eq(number_width(y), 5);
   ck_assert_int_eq(number_integer(y), 5);

   number_t z = number_new("5'b1xx", NULL);
   ck_assert_int_eq(z.common.tag, TAG_BIGNUM);
   fail_if(number_is_defined(z));
   fail_if(number_signed(z));
   ck_assert_int_eq(number_width(z), 5);

   number_t n1 = number_new("1'bx", NULL);
   ck_assert_int_eq(n1.common.tag, TAG_BIGNUM);
   fail_if(number_is_defined(n1));
   fail_if(number_signed(n1));
   ck_assert_int_eq(number_width(n1), 1);

   number_t n2 = number_new("456", NULL);
   ck_assert_int_eq(n2.common.tag, TAG_BIGNUM);
   fail_unless(number_is_defined(n2));
   fail_unless(number_signed(n2));
   ck_assert_int_eq(number_width(n2), 32);
}
END_TEST

START_TEST(test_number2)
{
   struct {
      const char *input;
      unsigned    width;
      int64_t     ival;
      const char *string;
   } cases[] = {
      { "1'b1",          1,   1,           "1'b1"      },
      { "5'b100",        5,   4,           "5'd4"      },
      { "1",             32,  1,           "1"         },
      { "42",            32,  42,          "42"        },
      { "251251",        32,  251251,      "251251"    },
      { "'shffffFFff",   32,  -1,          "-1"        },
      { "33'h100000000", 33,  0x100000000,
        "33'b100000000000000000000000000000000"        },
      { "64'b0",         64,  0,           "64'b0"     },
      { "64'b101",       64,  5,           "64'b101"   },
      { "8'b00_01",      8,   1,           "8'd1"      },
      { "128'bx",        128, 0,           "128'bx"    },
      { "4'h12",         4,   2,           "4'd2"      },
      { "1'b110",        1,   0,           "1'b0"      },
      { "1_000",         32,  1000,        "1000"      },
      { "6'o02",         6,   2,           "6'd2"      },
      { "4'o_1",         4,   1,           "4'd1"      },
      { "16'h_a_5",      16,  0xa5,        "16'd165"   },
      { "2_0'b0",        20,  0,           "20'd0"     },
   };

   const error_t expect[] = {
      { LINE_INVALID, "excess digits in hex constant 4'h12" },
      { LINE_INVALID, "excess digits in binary constant 1'b110" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();

   for (int i = 0; i < ARRAY_LEN(cases); i++) {
      number_t n = number_new(cases[i].input, NULL);
      ck_assert_int_eq(number_width(n), cases[i].width);

      if (cases[i].width <= 64)
         ck_assert_int_eq(number_integer(n), cases[i].ival);

      tb_rewind(tb);
      number_print(n, tb);
      ck_assert_str_eq(tb_get(tb), cases[i].string);
   }

   check_expected_errors();
}
END_TEST

START_TEST(test_pp1)
{
   input_from_file(TESTDIR "/vlog/pp1.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "\n"
      " // comment\n"
      "bar = 1\n"
      "   // Another comment\n"
      "pass\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "pass\n"
      "\n"
      "\""TESTDIR "/vlog/pp1.v""\"\n"
      "16\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n");
}
END_TEST

START_TEST(test_empty1)
{
   input_from_buffer("", 0, FILE_INVALID, SOURCE_VERILOG);

   fail_unless(vlog_parse() == NULL);

   freeze_global_arena();   // Should not crash

   fail_if_errors();
}
END_TEST

START_TEST(test_timescale1)
{
   input_from_file(TESTDIR "/vlog/timescale1.v");

   const error_t expect[] = {
      {  2, "invalid order of magnitude in `timescale directive" },
      {  3, "unexpected identifier while parsing timescale compiler "
         "directive, expecting one of unsigned number or time literal" },
      {  3, "invalid order of magnitude in `timescale directive" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_unless(m == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_gate1)
{
   input_from_file(TESTDIR "/vlog/gate1.v");

   const error_t expect[] = {
      {  6, "duplicate declaration of 'p1'" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp2)
{
   input_from_file(TESTDIR "/vlog/pp2.v");

   const error_t expect[] = {
      {  1, "unexpected `else while parsing block of text" },
      {  3, "unexpected `endif while parsing block of text" },
      {  5, "unexpected `elsif while parsing block of text" },
      {  7, "unexpected comment while parsing ifdef condition" },
      {  9, "unexpected comment while parsing ifdef condition" },
      { 13, "unexpected comment while parsing ifdef condition" },
      { 21, "unexpected end of file while parsing conditional compilation" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   check_expected_errors();
}
END_TEST

START_TEST(test_specify1)
{
   input_from_file(TESTDIR "/vlog/specify1.v");

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_udp1)
{
   input_from_file(TESTDIR "/vlog/udp1.v");

   const error_t expect[] = {
      { 13, "no visible declaration for 'z'" },
      { 13, "the first port of a primitive must be an output" },
      { 13, "all ports of a primitive except the first must be inputs" },
      { 25, "expected 3 symbols in UDP table entry but have 2" },
      { 58, "a sequential input list may have at most one edge indicator" },
      { 63, "unexpected identifier while parsing integral number, " },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 6; i++) {
      vlog_node_t udp = vlog_parse();
      fail_if(udp == NULL);
      fail_unless(vlog_kind(udp) == V_PRIMITIVE);

      vlog_check(udp);
   }

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_implicit1)
{
   input_from_file(TESTDIR "/vlog/implicit1.v");

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   vlog_check(m);

   ck_assert_int_eq(vlog_decls(m), 6);

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_struct1)
{
   input_from_file(TESTDIR "/vlog/struct1.sv");

   const error_t expect[] = {
      { 14, "duplicate declaration of 'a'" },
      { 19, "struct has no field named 'c'" },
      { 20, "prefix is not a struct, union, or class" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   ck_assert_int_eq(vlog_decls(m), 3);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_struct2)
{
   input_from_file(TESTDIR "/vlog/struct2.sv");

   const error_t expect[] = {
      { 14, "data type 't_pair' cannot be used in an expression" },
      { 14, "'t_pair' cannot be assigned in a procedural block" },
      { 15, "value of type 'integral' is not compatible with 'struct'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_enum1)
{
   input_from_file(TESTDIR "/vlog/enum1.sv");

   const error_t expect[] = {
      {  6, "'a' is not a data type" },
      { 20, "'x' has no method named 'invalid'" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   ck_assert_int_eq(vlog_decls(m), 8);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_enum2)
{
   input_from_file(TESTDIR "/vlog/enum2.sv");

   const error_t expect[] = {
      {  8, "cannot reference variable 'zz' in constant expression" },
      { 10, "enum names 'aa' and 'bb' both have value 1" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check_fold(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_union1)
{
   input_from_file(TESTDIR "/vlog/union1.sv");

   vlog_node_t m = do_parse_check(V_MODULE);
   ck_assert_int_eq(vlog_decls(m), 4);

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_param1)
{
   input_from_file(TESTDIR "/vlog/param1.v");

   set_default_keywords(VLOG_1800_2023);

   const error_t expect[] = {
      {  4, "duplicate declaration of 'p1'" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 2; i++) {
      vlog_node_t m = vlog_parse();
      fail_if(m == NULL);
      fail_unless(vlog_kind(m) == V_MODULE);
   }

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_param2)
{
   input_from_file(TESTDIR "/vlog/param2.v");

   set_default_keywords(VLOG_1800_2023);

   const error_t expect[] = {
      { 13, "duplicate declaration" },
      { 18, "local parameter declaration must have a default value" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m1 = vlog_parse();
   fail_if(m1 == NULL);
   fail_unless(vlog_kind(m1) == V_MODULE);

   vlog_check(m1);

   vlog_node_t m2 = vlog_parse();
   fail_if(m2 == NULL);
   fail_unless(vlog_kind(m2) == V_MODULE);

   vlog_node_t p2 = vlog_decl(m2, 1);
   fail_unless(vlog_kind(p2) == V_LOCALPARAM);

   vlog_check(m2);

   vlog_node_t m3 = vlog_parse();
   fail_if(m3 == NULL);
   fail_unless(vlog_kind(m3) == V_MODULE);

   vlog_node_t p3 = vlog_decl(m3, 0);
   fail_unless(vlog_kind(p3) == V_LOCALPARAM);
   vlog_node_t p3v = vlog_value(p3);
   fail_unless(vlog_kind(p3v) == V_MIN_TYP_MAX);

   vlog_node_t min = vlog_left(p3v);
   fail_unless(number_integer(vlog_number(min)) == 5);

   vlog_node_t typ = vlog_value(p3v);
   fail_unless(number_integer(vlog_number(typ)) == 6);

   vlog_node_t max = vlog_right(p3v);
   fail_unless(number_integer(vlog_number(max)) == 7);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp3)
{
   input_from_file(TESTDIR "/vlog/pp3.v");

   const error_t expect[] = {
      {  3, "macro 'FOO' undefined" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "\n"
      "    // Warning\n");

   check_expected_errors();
}
END_TEST

START_TEST(test_concat1)
{
   input_from_file(TESTDIR "/vlog/concat1.v");

   const error_t expect[] = {
      { 12, "cannot reference net 'z' in constant expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check_fold(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp4)
{
   input_from_file(TESTDIR "/vlog/pp4.v");

   const error_t expect[] = {
      { 16, "unexpected module while parsing expression" },
      {  0, "this token was unexpected" },
      {  0, "while expanding macro MACRO2" },
      {  0, "while expanding macro MACRO1" },
      { 21, "unexpected wire while parsing net declaration assignment" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, true);

   file_ref_t file_ref = loc_file_ref(TESTDIR "/vlog/pp4.v", NULL);

   input_from_buffer(tb_get(tb), tb_len(tb), file_ref, SOURCE_VERILOG);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_casename)
{
   input_from_file(TESTDIR "/vlog/casename.v");

   // The names of Verilog units are case sensitive
   static const char *names[] = { "WORK.NAME", "WORK.\\name\\" };

   for (int i = 0; i < 2; i++) {
      vlog_node_t m = do_parse_check(V_MODULE);
      ck_assert_str_eq(istr(vlog_ident(m)), names[i]);
      lib_put_vlog(lib_work(), m);
   }

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_const1)
{
   input_from_file(TESTDIR "/vlog/const1.v");

   set_default_keywords(VLOG_1800_2023);

   const error_t expect[] = {
      {  4, "cannot reference net 'w1' in constant expression" },
      { 11, "cannot call system function '$time' in constant expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check_fold(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_case1)
{
   input_from_file(TESTDIR "/vlog/case1.v");

   const error_t expect[] = {
      { 11, "no visible declaration for 'aaa'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_case2)
{
   input_from_file(TESTDIR "/vlog/case2.v");

   const error_t expect[] = {
      { 13, "multiple default statements within a single case statement" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_direct1)
{
   input_from_file(TESTDIR "/vlog/direct1.v");

   set_default_keywords(VLOG_1800_2023);

   const error_t expect[] = {
      { 11, "unexpected identifier while parsing default_nettype directive, "
        "expecting one of wire, tri, tri0, tri1, wand, triand, wor, trior," },
      { 15, "no visible declaration for 'x'" },
      { 29, "unexpected wire while parsing unconnected_drive directive, "
        "expecting one of pull0 or pull1" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 2; i++)
      do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_string1)
{
   static const struct {
      const char *input;
      const char *output;
   } cases[] = {
      { "hello", "hello" },
      { "", "" },
      { "1\0002", "1\0002" },
   };

   for (int i = 0; i < ARRAY_LEN(cases); i++) {
      number_t n = number_from_string(cases[i].input, strlen(cases[i].input));
      ck_assert(number_is_defined(n));

      const int width = number_width(n);
      ck_assert_int_eq(width, strlen(cases[i].output) * 8);

      for (int j = 0; j < width / 8; j++)
         ck_assert_msg(number_byte(n, width/8 - 1 - j) == cases[i].output[j],
                       "%s != %s", cases[i].input, cases[i].output);
   }
}
END_TEST

START_TEST(test_generate1)
{
   input_from_file(TESTDIR "/vlog/generate1.v");

   const error_t expect[] = {
      { 11, "cannot specify both a label and a name for the same block" },
      { 12, "'g2' does not match label 'g1'" },
      { 13, "block does not have a label" },
      {  3, "cannot reference net 'x' in constant expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m1 = do_parse_only(V_MODULE);
   vlog_check(m1);
   vlog_fold(m1, get_mir(), get_jit());

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_tfcall1)
{
   input_from_file(TESTDIR "/vlog/tfcall1.sv");

   const error_t expect[] = {
      { 36, "return statement can only be used in a subroutine" },
      { 39, "'bob' does not match task name 'task3'" },
      { 42, "'blah' does not match function name 'func2'" },
      { 11, "no visible declaration for 'not_here'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_tfcall2)
{
   input_from_file(TESTDIR "/vlog/tfcall2.sv");

   const error_t expect[] = {
      { 40, "return statement in a task cannot have an expression" },
      { 44, "return statement in a non-void function must have an expression" },
      { 53, "completely declared port 'z' cannot be declared again in a data "
        "type declaration" },
      { 60, "expected at least 1 argument for 'optarg1' but have 0" },
      { 60, "variable 'r1' is initialised each time the block is entered" },
      { 61, "expected at most 2 argument for 'optarg1' but have 3" },
      { 61, "variable 'r2' is initialised each time the block is entered" },
      { 64, "'optarg1' argument 'x' cannot be empty as it does not have "
        "a default value" },
      { 71, "expected at least 1 argument for 'optarg2' but have 0" },
      { 71, "variable 'r' is initialised each time the block is entered" },
      { 72, "missing 'optarg2' argument 'y' without a default value" },
      {  9, "expected 2 arguments for 'sum' but have 1" },
      { 10, "expected 2 arguments for 'sum' but have 3" },
      { 13, "'x4' is not a function" },
      { 27, "ignoring result of function 'no_args' called as a statement" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_attr1)
{
   input_from_file(TESTDIR "/vlog/attr1.v");

   set_default_keywords(VLOG_1800_2023);

   const error_t expect[] = {
      { 11, "attribute instance is not allowed here" },
      { 13, "named and ordered port connections should not be mixed" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 2; i++)
      do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_initial1)
{
   input_from_file(TESTDIR "/vlog/initial1.v");

   const error_t expect[] = {
      { 9, "unexpected reg while parsing statement item, expecting one of " },
      { 14, "initial block does not have a label" },
      { 16, "'another_label' does not match label 'a_label'" },
      { 22, "unexpected reg while parsing statement item, expecting one of " },
      { 28, "fork block does not have a label" },
      { 30, "'fork5' does not match label 'fork4'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_nets1)
{
   input_from_file(TESTDIR "/vlog/nets1.v");

   const error_t expect[] = {
      {  3, "sorry, the delay of net 'n1' is ignored as it is not assigned "
         "in its declaration" },
      {  4, "sorry, the delay of net 'n2' is ignored as it is not assigned "
         "in its declaration" },
      { 10, "charge strength only allowed with the trireg keyword" },
      { 12, "sorry, the delay of net 'n8' is ignored as it is not assigned "
         "in its declaration" },
      { 13, "vectored and scalared keywords are only allowed with at least "
        "a packed dimension" },
      { 13, "sorry, the delay of net 'n9' is ignored as it is not assigned "
         "in its declaration" },
      { 17, "sorry, the delay of net 'n11' is ignored as it is not assigned "
         "in its declaration" },
      { 27, "unexpected highz1 while parsing strength1, expecting one of "
        "supply1, strong1, pull1 or weak1" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m1 = do_parse_only(V_MODULE);
   vlog_check(m1);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_keywords)
{
   input_from_file(TESTDIR "/vlog/keywords.v");

   const error_t expect[] = {
      {  9, "'logic' is a keyword in System Verilog 1800-2005" },
      { 13, "`end_keywords directive without matching `begin_keywords" },
      { 14, "\"fizz\" is not a recognised Verilog or System Verilog version" },
      { 15, "unexpected unsigned number while parsing keywords directive, "
        "expecting string" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 2; i++)
      do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_error1)
{
   input_from_file(TESTDIR "/vlog/error1.v");

   const error_t expect[] = {
      {  2, "no data type declaration for 'foo'" },
      {  6, "'error1' does not match module name 'error2'" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 2; i++)
      do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp5)
{
   input_from_file(TESTDIR "/vlog/pp5.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(tb_get(tb), "\n\n\n\n\n\n\n\n\n\n //  `ifdef VERIFIC\n");
}
END_TEST

START_TEST(test_integers1)
{
   input_from_file(TESTDIR "/vlog/integers1.sv");

   const error_t expect[] = {
      {  21, "unexpected identifier while parsing statement item, expecting ;" },
      {  28, "unexpected ' while parsing statement item, expecting ;" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp6)
{
   add_include_dir(TESTDIR "/vlog");

   input_from_file(TESTDIR "/vlog/pp6.v");

   const error_t expect[] = {
      {  2, "macro 'bad' undefined" },
      {  4, "only white space or a comment may appear on the same "
         "line as an `include directive" },
      {  4, "cannot find foo in the current working directory" },
      {  5, "cannot find not.here in the current working directory" },
      {  0, "searched include directory " TESTDIR "/vlog" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "one\n"
      "hello\n"
      "\n"
      "two\n");

   check_expected_errors();
}
END_TEST

START_TEST(test_label1)
{
   input_from_file(TESTDIR "/vlog/label1.v");

   const error_t expect[] = {
      { 10, "cannot specify both a statement label and a block name" },
      { 20, "cannot specify both a statement label and a block name" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_href1)
{
   input_from_file(TESTDIR "/vlog/href1.v");

   const error_t expect[] = {
      {  5, "prefix of hierarchical identifier is not an instance" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_package1)
{
   input_from_file(TESTDIR "/vlog/package1.sv");

   const error_t expect[] = {
      {  3, "'different_name' does not match package name 'dummy_pkg'" },
      { 15, "no visible declaration for 'b'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_PACKAGE);
   do_parse_only(V_PACKAGE);
   do_parse_only(V_NAMESPACE);
   do_parse_only(V_PACKAGE);
   do_parse_only(V_NAMESPACE);
   do_parse_only(V_PACKAGE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_class1)
{
   input_from_file(TESTDIR "/vlog/class1.sv");

   const error_t expect[] = {
      { 12, "'foo_t' does not match class name 'bar_t'" },
      { 18, "new class expression must have class type" },
      { 20, "class 'foo_t' has no field named 'c'" },
      { 23, "'bob' does not match program name 'main'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_class2)
{
   input_from_file(TESTDIR "/vlog/class2.sv");

   const error_t expect[] = {
      { 20, "invalid operands for binary expression" },
      {  0, "have 'int' and 'class'" },
      { 22, "invalid operands for binary expression" },
      {  0, "have 'class' and 'class'" },
      { 23, "value of type 'bar_t' is not compatible with 'foo_t'" },
      { 24, "value of type 'integral' is not compatible with 'class'" },
      { 25, "value of type 'bar_t' is not compatible with 'foo_t'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_class3)
{
   input_from_file(TESTDIR "/vlog/class3.sv");

   do_parse_check(V_PACKAGE);
   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_namespace1)
{
   input_from_file(TESTDIR "/vlog/namespace1.sv");

   do_parse_only(V_NAMESPACE);
   do_parse_only(V_MODULE);
   do_parse_only(V_NAMESPACE);

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_real1)
{
   input_from_file(TESTDIR "/vlog/real1.v");

   const error_t expect[] = {
      {  8, "invalid operands for binary expression" },
      {  9, "invalid operands for binary expression" },
      { 10, "invalid operands for binary expression" },
      { 11, "invalid operands for binary expression" },
      {  0, "have 'real' and 'real'" },
      { 13, "value of type 'real' cannot be indexed" },
      { 14, "invalid operands for unary expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_simp1)
{
   input_from_file(TESTDIR "/vlog/simp1.v");

   vpi_context_new();

   vlog_node_t m = do_parse_check_fold(V_MODULE);

   const int64_t expect[] = { 5, 1, 7, 1, 2, 2, -4, 6, -2, -4, 4, 3 };

   ck_assert_int_eq(ARRAY_LEN(expect), vlog_decls(m));

   for (int i = 0; i < ARRAY_LEN(expect); i++) {
      vlog_node_t d = vlog_decl(m, i), value = vlog_value(d);
      if (vlog_kind(value) == V_NUMBER) {
         number_t n = vlog_number(value);
         if (number_integer(n) == expect[i])
            continue;
      }

      vlog_dump(d, 0);
      ck_abort_msg("expected constant %"PRIi64, expect[i]);
   }

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_lower1)
{
   input_from_file(TESTDIR "/vlog/lower1.v");

   run_elab();

   mir_context_t *mc = get_mir();

   {
      mir_unit_t *mu = mir_get_unit(mc, ident_new("WORK.LOWER1#0"));
      ck_assert_ptr_nonnull(mu);

      static const mir_match_t bb0[] = {
         { MIR_OP_PACKAGE_INIT, LINK("NVC.VERILOG") },
         { MIR_OP_LINK_VAR, LINK("NVC.VERILOG"), NODE(_),
           EXTVAR("NVC.VERILOG.T_WIRE$resolution") },
         { MIR_OP_DEBUG_LOCUS },
         { MIR_OP_INIT_SIGNAL },
         { MIR_OP_RESOLVE_SIGNAL },
         { MIR_OP_STORE, VAR("x") },
         { MIR_OP_DEBUG_LOCUS },
         { MIR_OP_INIT_SIGNAL },
         { MIR_OP_RESOLVE_SIGNAL },
         { MIR_OP_STORE, VAR("y") },
         { MIR_OP_DEBUG_LOCUS },
         { MIR_OP_INIT_SIGNAL },
         { MIR_OP_RESOLVE_SIGNAL },
         { MIR_OP_STORE, VAR("z") },
         { MIR_OP_DEBUG_LOCUS },
         { MIR_OP_INIT_SIGNAL },
         { MIR_OP_STORE, VAR("r") },
         { MIR_OP_CONTEXT_UPREF, ENUM(0) },
         { MIR_OP_CLOSURE, LINK("WORK.LOWER1#0.assign#3#9") },
         { MIR_OP_DEBUG_LOCUS },
         { MIR_OP_PROCESS_INIT },
         { MIR_OP_CLOSURE, LINK("WORK.LOWER1#0.always#6#2") },
         { MIR_OP_DEBUG_LOCUS },
         { MIR_OP_PROCESS_INIT },
         { MIR_OP_RETURN },
      };
      mir_match(mu, 0, bb0);
   }

   {
      mir_unit_t *mu = mir_get_unit(mc, ident_new("WORK.LOWER1#0.always#6#2"));
      ck_assert_ptr_nonnull(mu);

      static const mir_match_t bb0[] = {
         { MIR_OP_VAR_UPREF, ENUM(1), UPREF("x") },
         { MIR_OP_LOAD },
         { MIR_OP_LEVEL_TRIGGER },
         { MIR_OP_STORE, VAR("trigger") },
         { MIR_OP_SCHED_EVENT },
         { MIR_OP_RETURN },
      };
      mir_match(mu, 0, bb0);

      static const mir_match_t bb1[] = {
         { MIR_OP_WAIT, BLOCK(2) },
      };
      mir_match(mu, 1, bb1);

      static const mir_match_t bb2[] = {
         { MIR_OP_VAR_UPREF, ENUM(1), UPREF("r") },
         { MIR_OP_LOAD },
         { MIR_OP_VAR_UPREF, ENUM(1), UPREF("x") },
         { MIR_OP_LOAD },
         { MIR_OP_RESOLVED },
         { MIR_OP_LOAD },
         { MIR_OP_PACK },
         { MIR_OP_UNARY, ENUM(MIR_VEC_LOG_NOT) },
         { MIR_OP_UNPACK },
         { MIR_OP_DEPOSIT_SIGNAL },
         { MIR_OP_JUMP, BLOCK(1) },
      };
      mir_match(mu, 2, bb2);
   }

   fail_if_errors();
}
END_TEST

START_TEST(test_pp7)
{
   input_from_file(TESTDIR "/vlog/pp7.v");

   const error_t expect[] = {
      { 12, "unterminated block comment" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "// This file has DOS line endings\n"
      "1234\n"
      "/* `endif */\n"
      "/*/ a multi-line\n"
      " comment\n"
      "\n"
      " `endif\n"
      "*/\n"
      "\n"
      "\n"
      " /*\n"
      "  * untermintated\n");

   check_expected_errors();
}
END_TEST

START_TEST(test_pp8)
{
   input_from_file(TESTDIR "/vlog/pp8.v");

   const error_t expect[] = {
      {  7, "macro 'add' is missing argument 'y' with no default value" },
      {  8, "macro 'baz' undefined" },
      { 10, "macro 'foo' requires exactly 1 arguments" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "((1) + (2))\n"
      "hello\n"
      "\n"
      "assert(x == y);\n"
      "(((1 + 2)) + (ident))\n"
      "((1) + (y)) // Error\n"
      "(4, 5, 6) // Warning\n"
      "\n"
      " // Error\n"
      "\n"
      "'hAbCdEf10 * 'hAbCdEf10         // hex literal (no size)\n"
      "12'b0100_0000_0000 * 12'b0100_0000_0000 // unsigned binary literal (with underscores)\n"
      "12'd1024 * 12'd1024           // unsigned decimal literal\n"
      "12'sh400 * 12'sh400           // signed hex literal\n"
      "12'o2000 * 12'o2000           // unsigned octal literal\n"
      );

   check_expected_errors();
}
END_TEST

START_TEST(test_generate2)
{
   input_from_file(TESTDIR "/vlog/generate2.v");

   set_default_keywords(VLOG_1800_2023);

   // Should parse and check without errors: generate case and else-if
   vlog_node_t m = do_parse_check(V_MODULE);
   fail_unless(vlog_stmts(m) > 0);
}
END_TEST

START_TEST(test_pp9)
{
   input_from_file(TESTDIR "/vlog/pp9.v");

   // Test that macro expansion inside tokens works correctly in
   // precise mode (used during analysis).  32'd`MY_VAL should
   // expand to 32'd42 without location tracking directives
   // breaking the number literal.
   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, true);   // precise=true, as in -a

   // Feed the preprocessed text back to the parser
   file_ref_t file_ref = loc_file_ref(TESTDIR "/vlog/pp9.v", NULL);
   input_from_buffer(tb_get(tb), tb_len(tb), file_ref, SOURCE_VERILOG);

   set_default_keywords(VLOG_1800_2023);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);
}
END_TEST

START_TEST(test_const2)
{
   input_from_file(TESTDIR "/vlog/const2.v");

   set_default_keywords(VLOG_1800_2023);

   const error_t expect[] = {
      { 37, "cannot reference net 'w1' in constant expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check_fold(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp10)
{
   input_from_file(TESTDIR "/vlog/pp10.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "// Test `define with trailing // comment (IEEE 1364-2005 §19.3.1).\n"
      "// The comment is NOT part of the macro text.\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "10'b0011110110   42               \"hello\"         \n");

   fail_if_errors();
}
END_TEST

START_TEST(test_pp11)
{
   input_from_file(TESTDIR "/vlog/pp11.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "\n"
      "module pp11;\n"
      "  reg mem_do_wdata;\n"
      "\n"
      "  initial begin\n"
      "    if (mem_do_wdata)\n"
      "      empty_statement;\n"
      "  end\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "  task empty_statement;\n"
      "    begin end\n"
      "  endtask\n"
      "endmodule\n");

   fail_if_errors();
}
END_TEST

START_TEST(test_simp2)
{
   input_from_file(TESTDIR "/vlog/simp2.v");

   vlog_node_t m = do_parse_check_fold(V_MODULE);

   vlog_node_t p1 = vlog_decl(m, 1);
   ck_assert_vlog_kind(p1, V_LOCALPARAM);
   ck_assert_vlog_kind(vlog_value(p1), V_NUMBER);

   number_t p1n = vlog_number(vlog_value(p1));
   ck_assert_int_eq(number_width(p1n), 32);
   ck_assert(!number_is_defined(p1n));

   vlog_node_t p2 = vlog_decl(m, 2);
   ck_assert_vlog_kind(p2, V_LOCALPARAM);
   ck_assert_vlog_kind(vlog_value(p2), V_NUMBER);

   number_t p2n = vlog_number(vlog_value(p2));
   ck_assert_int_eq(number_width(p2n), 32);
   ck_assert(!number_is_defined(p2n));

   vlog_node_t p3 = vlog_decl(m, 3);
   ck_assert_vlog_kind(p3, V_LOCALPARAM);

   vlog_node_t p3t = vlog_type(p3);
   ck_assert_vlog_kind(p3t, V_DATA_TYPE);
   ck_assert_int_eq(vlog_subkind(p3t), DT_LOGIC);
   ck_assert(!(vlog_flags(p3t) & VLOG_F_SIGNED));

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_lower2)
{
   input_from_file(TESTDIR "/vlog/lower2.v");

   run_elab();

   mir_context_t *mc = get_mir();

   {
      mir_unit_t *mu = mir_get_unit(mc, ident_new("WORK.LOWER2#0.initial#5#2"));
      ck_assert_ptr_nonnull(mu);

      static const mir_match_t bb1[] = {
         { MIR_OP_VAR_UPREF, ENUM(1), UPREF("y1") },
         { MIR_OP_LOAD },
         { MIR_OP_VAR_UPREF, ENUM(1), UPREF("x") },
         { MIR_OP_LOAD },
         { MIR_OP_RESOLVED },
         { MIR_OP_ARRAY_REF, NODE(_), CONST(3) },
         { MIR_OP_PACK },
         { MIR_OP_UNPACK },
         { MIR_OP_DEPOSIT_SIGNAL },
         { MIR_OP_RETURN },
      };
      mir_match(mu, 1, bb1);
   }

   {
      mir_unit_t *mu = mir_get_unit(mc, ident_new("WORK.LOWER2#0.initial#7#2"));
      ck_assert_ptr_nonnull(mu);

      static const mir_match_t bb1[] = {
         { MIR_OP_VAR_UPREF, ENUM(1), UPREF("y2") },
         { MIR_OP_LOAD },
         { MIR_OP_VAR_UPREF, ENUM(1), UPREF("x") },
         { MIR_OP_LOAD },
         { MIR_OP_RESOLVED },
         { MIR_OP_ARRAY_REF, NODE(_), CONST(5) },
         { MIR_OP_CONST_VEC },
         { MIR_OP_UNPACK },
         { MIR_OP_COPY, VAR("tmp1") },
         { MIR_OP_PACK },
         { MIR_OP_UNPACK },
         { MIR_OP_DEPOSIT_SIGNAL },
         { MIR_OP_RETURN },
      };
      mir_match(mu, 1, bb1);
   }

   fail_if_errors();
}
END_TEST

START_TEST(test_lower3)
{
   input_from_file(TESTDIR "/vlog/lower3.sv");

   run_elab();

   mir_context_t *mc = get_mir();

   mir_unit_t *mu = mir_get_unit(mc, ident_new("WORK.LOWER3#0.initial#5#3"));
   ck_assert_ptr_nonnull(mu);

   static const mir_match_t bb1[] = {
      { MIR_OP_VAR_UPREF, ENUM(1), UPREF("sum") },
      { MIR_OP_LOAD },
      { MIR_OP_CONST_VEC },
      { MIR_OP_UNPACK },
      { MIR_OP_DEPOSIT_SIGNAL, NODE(_), CONST(32) },
      { MIR_OP_VAR_UPREF, ENUM(1), UPREF("idx") },
      { MIR_OP_LOAD },
      { MIR_OP_CONST_VEC },
      { MIR_OP_UNPACK },
      { MIR_OP_DEPOSIT_SIGNAL, NODE(_), CONST(1) },
      { MIR_OP_STORE, VAR("idx") },
      { MIR_OP_JUMP, BLOCK(4) },
   };
   mir_match(mu, 1, bb1);

   static const mir_match_t bb2[] = {
      { MIR_OP_LOAD, VAR("idx") },
      { MIR_OP_LOAD },
      { MIR_OP_RESOLVED },
      { MIR_OP_PACK },
      { MIR_OP_BINARY, ENUM(MIR_VEC_ADD) },
      { MIR_OP_LOAD },
      { MIR_OP_UNPACK },
      { MIR_OP_DEPOSIT_SIGNAL, NODE(_), CONST(32) },
      { MIR_OP_JUMP, BLOCK(3) },
   };
   mir_match(mu, 2, bb2);

   static const mir_match_t bb3[] = {
      { MIR_OP_LOAD, VAR("idx") },
      { MIR_OP_CONST_VEC },
      { MIR_OP_BINARY, ENUM(MIR_VEC_ADD) },
      { MIR_OP_STORE, VAR("idx") },
      { MIR_OP_JUMP, BLOCK(4) },
   };
   mir_match(mu, 3, bb3);

   static const mir_match_t bb4[] = {
      { MIR_OP_LOAD, VAR("idx") },
      { MIR_OP_CONST_VEC },
      { MIR_OP_CAST },
      { MIR_OP_BINARY, ENUM(MIR_VEC_LT) },
      { MIR_OP_TEST },
      { MIR_OP_COND, NODE(_), BLOCK(2), BLOCK(5) },
   };
   mir_match(mu, 4, bb4);

   fail_if_errors();
}
END_TEST

START_TEST(test_force1)
{
   input_from_file(TESTDIR "/vlog/force1.v");

   const error_t expect[] = {
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m1 = do_parse_only(V_MODULE);
   vlog_check(m1);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_constfunc1)
{
   input_from_file(TESTDIR "/vlog/constfunc1.v");

   const error_t expect[] = {
      { 16, "cannot reference variable 'i' in constant expression" },
      { 22, "cannot call non-constant user function 'get_i' in constant "
        "expression" },
      { 25, "cannot reference variable 'i' in constant expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   vpi_context_new();

   do_parse_check_fold(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp12)
{
   input_from_file(TESTDIR "/vlog/pp12.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "bit_out = data[1];\n");

   fail_if_errors();
}
END_TEST

START_TEST(test_pp13)
{
   add_include_dir(TESTDIR "/vlog");

   input_from_file(TESTDIR "/vlog/pp13.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(tb_get(tb), "\n\n\n\n8\n");

   fail_if_errors();
}
END_TEST

START_TEST(test_pp14)
{
   input_from_file(TESTDIR "/vlog/pp14.v");

   const error_t expect[] = {
      { 15, "macro 'MACRO1' is missing argument 'c' with no default value" },
      { 16, "macro 'MACRO2' requires exactly 3 arguments, 4 were given" },
      { 17, "macro 'MACRO3' requires arguments" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "$display(5,,2,,3);\n"
      "$display(1,,\"B\",,3);\n"
      "$display(5,,2,,);\n"
      "\n"
      "\n"
      "$display(1,,,,3);\n"
      "$display(5,,2,,\"C\");\n"
      "$display(5,,2,,\"C\");\n"
      "\n"
      "\n"
      "$display(1,,0,,\"C\");\n"
      "$display(5,,0,,\"C\");\n"
      "\n"
      "$display(1,,\"B\",,c);       // ILLEGAL: b and c omitted, no default for c\n"
      "$display(5,,,,3); // ILLEGAL: more argument than declared\n"
      "$display(a,,b,,c);             // ILLEGAL: parentheses required\n");

   check_expected_errors();
}

START_TEST(test_href2)
{
   input_from_file(TESTDIR "/vlog/href2.v");

   vlog_node_t m1 = do_parse_check(V_MODULE);
   vlog_check(m1);

   vlog_node_t m2 = do_parse_check(V_MODULE);
   vlog_check(m2);

   jit_t *j = get_jit();
   rt_model_t *m = model_new(j, NULL);
   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();

   object_t *top[2] = { vlog_to_object(m1), vlog_to_object(m2) };

   tree_t e = elab(top, ARRAY_LEN(top), j, ur, mc, NULL, NULL, m);
   ck_assert_ptr_nonnull(e);

   model_free(m);

   fail_if_errors();
}
END_TEST

START_TEST(test_href3)
{
   input_from_file(TESTDIR "/vlog/href3.v");

   const error_t expect[] = {
      {  7, "name 'xxx' not found in 'u1'" },
      {  0, "'u1' is an instance of WORK.SUB1" },
      {  8, "cannot find 'glbl' in hierarchical identifier" },
      { -1, NULL }
   };
   expect_errors(expect);

   run_elab();

   check_expected_errors();
}
END_TEST

START_TEST(test_constfunc2)
{
   input_from_file(TESTDIR "/vlog/constfunc2.v");

   vlog_node_t m = do_parse_check_fold(V_MODULE);

   vlog_node_t p1 = vlog_decl(m, 1);
   ck_assert_vlog_kind(p1, V_LOCALPARAM);
   ck_assert_vlog_kind(vlog_value(p1), V_NUMBER);

   number_t p1n = vlog_number(vlog_value(p1));
   ck_assert_int_eq(number_width(p1n), 4);
   ck_assert(number_is_defined(p1n));
   ck_assert_int_eq(number_integer(p1n), 10);

   vlog_node_t p3 = vlog_decl(m, 3);
   ck_assert_vlog_kind(p3, V_LOCALPARAM);
   ck_assert_vlog_kind(vlog_value(p3), V_USER_FCALL);  // Cannot fold now

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_disable1)
{
   input_from_file(TESTDIR "/vlog/disable1.v");

   const error_t expect[] = {
      {  7, "cannot disable 'x'" },
      {  6, "no visible label 'bar'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   check_expected_errors();
}
END_TEST

START_TEST(test_issue1596)
{
   input_from_file(TESTDIR "/vlog/issue1596.v");

   const error_t expect[] = {
      { 10, "unexpected identifier while parsing module or generate item" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   check_expected_errors();
}
END_TEST

START_TEST(test_issue1678)
{
   input_from_file(TESTDIR "/vlog/issue1678.v");

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_pp15)
{
   input_from_file(TESTDIR "/vlog/pp15.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "\n"
      "module pp15;\n"
      "  wire [1:0] in;\n"
      "  wire [1:0] out;\n"
      "\n"
      "  assign out = {in[0], in[1]};\n"
      "endmodule\n");

   fail_if_errors();
}
END_TEST

START_TEST(test_prop1)
{
   input_from_file(TESTDIR "/vlog/prop1.sv");

   const error_t expect[] = {
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   check_expected_errors();
}
END_TEST

START_TEST(test_prop2)
{
   input_from_file(TESTDIR "/vlog/prop2.sv");

   const error_t expect[] = {
      {  1, "sorry, checkers are not supported" },
      {  9, "'p2' does not match property name 'p1'" },
      { 12, "unexpected ) while parsing primary, expecting one of " },
      { 13, "unexpected identifier while parsing concurrent assertion "
         "statement, expecting one of ::, ?, inside or )" },
      { 14, "unexpected ) while parsing repetition, expecting one of ?, "
         "inside, : or ]" },
      { 15, "unexpected endsequence while parsing property declaration, "
         "expecting endproperty" },
      { 17, "sorry, sequence 's1' can only be used in a concurrent "
         "assertion" },
      { 18, "sorry, clocking block 'cb' can only be used in a concurrent "
         "assertion" },
      { 19, "sorry, let expression 'both' can only be used in a concurrent "
         "assertion" },
      { 23, "sorry, $assertoff has no effect on immediate assertions" },
      { 24, "sorry, the expect statement is not supported and does not wait "
         "for the property" },
      { 27, "unexpected endmodule while parsing statement, expecting one of "
         ": or end" },
      { 14, "sorry, 5 concurrent assertions in this file are not checked" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t p3 = vlog_parse();
   fail_if(p3 == NULL);
   fail_unless(vlog_kind(p3) == V_MODULE);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   // No implicit nets for the names in assertions
   const int ndecls = vlog_decls(m);
   for (int i = 0; i < ndecls; i++)
      fail_if(icmp(vlog_ident(vlog_decl(m, i)), "undeclared"));

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_prop3)
{
   input_from_file(TESTDIR "/vlog/prop3.sv");

   const error_t expect[] = {
      {  5, "sorry, sampled value function '$rose' can only be used in a "
         "concurrent assertion or in a procedure with a clock" },
      {  6, "sorry, sampled value function '$stable' can only be used in a "
         "concurrent assertion or in a procedure with a clock" },
      {  7, "sorry, sampled value function '$sampled' can only be used in a "
         "concurrent assertion or in a procedure with a clock" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_prop4)
{
   input_from_file(TESTDIR "/vlog/prop4.sv");

   const error_t expect[] = {
      {  8, "sorry, 2 concurrent assertions in this file are not checked, "
         "the first one: until is not supported" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_check(V_MODULE);

   // Two assertions with a process for each disable condition and two that
   // are only counted
   fail_unless(vlog_stmts(m) == 6);

   vlog_node_t p1 = NULL;
   int ndisable = 0, nskipped = 0;
   for (int i = 0; i < 6; i++) {
      vlog_node_t s = vlog_stmt(m, i);
      if (vlog_kind(s) == V_ASSERT) {
         nskipped++;
         continue;
      }

      fail_unless(vlog_kind(s) == V_ALWAYS);
      fail_unless(vlog_is_check(s));

      if (icmp(vlog_ident(s), "p1"))
         p1 = s;
      else if (vlog_subkind(s) == V_ALWAYS_COMB)
         ndisable++;
   }

   fail_unless(ndisable == 2);
   fail_unless(nskipped == 2);

   fail_if(p1 == NULL);
   vlog_node_t t = vlog_stmt(p1, 0);
   fail_unless(vlog_kind(t) == V_TIMING);

   vlog_node_t b = vlog_stmt(t, 0);
   fail_unless(vlog_kind(b) == V_SEQ_BLOCK);

   vlog_node_t c = vlog_stmt(b, vlog_stmts(b) - 1);
   fail_unless(vlog_kind(c) == V_CHECK);
   fail_unless(vlog_subkind(c) == V_CHECK_ASSERT);
   fail_unless(vlog_conds(c) == 2);

   vlog_node_t p = vlog_value(c);
   fail_unless(vlog_kind(p) == V_PROPERTY);
   fail_unless(vlog_subkind(p) == V_PROP_NEXT);
   fail_unless(vlog_subkind(vlog_param(p, 0)) == V_PROP_BOOL);

   vlog_node_t q = vlog_param(p, 1);
   fail_unless(vlog_subkind(q) == V_PROP_SEQUENCE);

   vlog_node_t d = vlog_param(q, 0);
   fail_unless(vlog_subkind(d) == V_PROP_DELAY);
   fail_unless(vlog_params(d) == 2);

   int64_t bound;
   fail_unless(vlog_get_const(vlog_left(d), &bound));
   ck_assert_int_eq(bound, 1);
   fail_unless(vlog_get_const(vlog_value(d), &bound));
   ck_assert_int_eq(bound, 3);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_fname1)
{
   input_from_file(TESTDIR "/vlog/fname1.sv");

   const error_t expect[] = {
      { 14, "function 'f' must be called with parentheses" },
      { 17, "function 'f' must be called with parentheses" },
      { 19, "function 'pf' must be called with parentheses" },
      { 20, "function 'f' must be called with parentheses" },
      { 21, "function 'f' must be called with parentheses" },
      { 22, "task 'tk' does not have a value" },
      { 23, "function 'f' must be called with parentheses" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t p = vlog_parse();
   fail_if(p == NULL);
   fail_unless(vlog_kind(p) == V_PACKAGE);
   lib_put_vlog(lib_work(), p);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_always1)
{
   input_from_file(TESTDIR "/vlog/always1.sv");

   const error_t expect[] = {
      {  5, "always_comb and always_latch procedures cannot contain timing "
         "controls" },
      {  9, "always_comb and always_latch procedures cannot contain timing "
         "controls" },
      { 13, "always_comb and always_latch procedures cannot contain timing "
         "controls" },
      { 17, "always_comb and always_latch procedures cannot contain timing "
         "controls" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pattern1)
{
   input_from_file(TESTDIR "/vlog/pattern1.sv");

   const error_t expect[] = {
      { 11, "struct or union has no field 'bogus'" },
      { 12, "cannot use structure pattern key with this data type" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp16)
{
   input_from_file(TESTDIR "/vlog/pp16.v");

   const error_t expect[] = {
      { 17, "unexpected module while parsing statement item" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, true);

   file_ref_t file_ref = loc_file_ref(TESTDIR "/vlog/pp16.v", NULL);
   input_from_buffer(tb_get(tb), tb_len(tb), file_ref, SOURCE_VERILOG);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pp17)
{
   input_from_file(TESTDIR "/vlog/pp17.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "\n"
      "\n"
      "\n"
      "module pp17;\n"
      "endmodule\n");

   fail_if_errors();
}
END_TEST

START_TEST(test_number3)
{
   uint64_t a, b;

   number_t u5 = number_new("5'b10101", NULL);
   number_word(u5, 0, &a, &b);
   ck_assert_uint_eq(a, UINT64_C(0x15));
   ck_assert_uint_eq(b, 0);
   number_word(u5, 1, &a, &b);
   ck_assert_uint_eq(a, 0);
   ck_assert_uint_eq(b, 0);

   number_t s5 = number_new("5'sb10101", NULL);
   number_word(s5, 0, &a, &b);
   ck_assert_uint_eq(a, UINT64_C(0xfffffffffffffff5));
   ck_assert_uint_eq(b, 0);
   number_word(s5, 100, &a, &b);
   ck_assert_uint_eq(a, UINT64_MAX);
   ck_assert_uint_eq(b, 0);

   number_t sx5 = number_new("5'sbx0101", NULL);
   number_word(sx5, 0, &a, &b);
   ck_assert_uint_eq(a, UINT64_C(0xfffffffffffffff5));
   ck_assert_uint_eq(b, UINT64_C(0xfffffffffffffff0));
   number_word(sx5, 1, &a, &b);
   ck_assert_uint_eq(a, UINT64_MAX);
   ck_assert_uint_eq(b, UINT64_MAX);

   number_t sz5 = number_new("5'sbz0101", NULL);
   number_word(sz5, 0, &a, &b);
   ck_assert_uint_eq(a, UINT64_C(0x5));
   ck_assert_uint_eq(b, UINT64_C(0xfffffffffffffff0));
   number_word(sz5, 1, &a, &b);
   ck_assert_uint_eq(a, 0);
   ck_assert_uint_eq(b, UINT64_MAX);

   number_t s68 = number_new("68'sh8_0123456789abcdef", NULL);
   number_word(s68, 0, &a, &b);
   ck_assert_uint_eq(a, UINT64_C(0x0123456789abcdef));
   ck_assert_uint_eq(b, 0);
   number_word(s68, 1, &a, &b);
   ck_assert_uint_eq(a, UINT64_C(0xfffffffffffffff8));
   ck_assert_uint_eq(b, 0);
   number_word(s68, 2, &a, &b);
   ck_assert_uint_eq(a, UINT64_MAX);
   ck_assert_uint_eq(b, 0);
}
END_TEST

START_TEST(test_pp18)
{
   input_from_file(TESTDIR "/vlog/pp18.v");

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "\n"
      "module pp18;\n"
      "  wire [3:0] i;\n"
      "  wire [7:0] o = \n"
      "    /* verilator lint_off WIDTH */ \n"
      "    ((8) == (4) ? i : {{((8) - (4)){1'b0}}, i}) \n"
      "    /* verilator lint_on WIDTH */;\n"
      "  wire [3:0] p = 1 /* a block comment */ + 1;\n"
      "  wire [3:0] q = 1 /* a block\n"
      "comment */ + 2;\n"
      "endmodule\n");

   fail_if_errors();
}
END_TEST

START_TEST(test_pp19)
{
   input_from_file(TESTDIR "/vlog/pp19.v");

   const error_t expect[] = {
      {  2, "macro 'bad' undefined" },
      {  8, "the text of the macro after `include must be a file name in "
         "quotes" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   ck_assert_str_eq(
      tb_get(tb),
      "\n"
      "\n"
      "\n"
      "one\n"
      "hello\n"
      "\n"
      "two x y\n"
      " three\n"
      "\n"
      "four\n");

   check_expected_errors();
}
END_TEST

START_TEST(test_unsupp1)
{
   input_from_file(TESTDIR "/vlog/unsupp1.sv");

   const error_t expect[] = {
      {  1, "sorry, extern declarations are not supported" },
      {  3, "sorry, configurations are not supported" },
      { 14, "sorry, the delay 1step is not supported" },
      { 20, "sorry, extern declarations are not supported" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   vlog_node_t i = vlog_parse();
   fail_if(i == NULL);
   fail_unless(vlog_kind(i) == V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_hiercall1)
{
   input_from_file(TESTDIR "/vlog/hiercall1.v");

   const error_t expect[] = {
      { 15, "'t' is not a function" },
      {  0, "'t' declared here" },
      { 16, "'f' is not a task" },
      { 17, "missing 'f' argument 'x' without a default value" },
      { 18, "expected at most 2 arguments for 'f' but have 3" },
      { 19, "name 'xxx' not found in 'u1'" },
      {  0, "'u1' is an instance of WORK.SUB1" },
      { -1, NULL }
   };
   expect_errors(expect);

   run_elab();

   check_expected_errors();
}
END_TEST

START_TEST(test_constvar1)
{
   input_from_file(TESTDIR "/vlog/constvar1.sv");

   const error_t expect[] = {
      {  3, "constant 'D' must have an initial value" },
      {  9, "cannot assign to constant 'L'" },
      {  0, "declared here" },
      { 10, "cannot assign to constant 'L'" },
      { 14, "cannot assign to constant 'C'" },
      { 15, "cannot assign to constant 'C'" },
      { 16, "cannot assign to constant 'C'" },
      { 18, "cannot assign to constant 'C'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_loop1)
{
   input_from_file(TESTDIR "/vlog/loop1.sv");

   const error_t expect[] = {
      {  5, "break statement can only be used in a loop" },
      {  6, "continue statement can only be used in a loop" },
      {  7, "foreach loop has 3 variables but 'a' only has 2 dimensions" },
      {  8, "cannot assign to constant 'i'" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_incdec2)
{
   input_from_file(TESTDIR "/vlog/incdec2.sv");

   const error_t expect[] = {
      {  4, "increment and decrement operators cannot be used" },
      {  5, "increment and decrement operators cannot be used" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_inside2)
{
   input_from_file(TESTDIR "/vlog/inside2.sv");

   const error_t expect[] = {
      {  8, "inside can only be used with the case keyword" },
      {  7, "invalid operands for binary expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_types2)
{
   input_from_file(TESTDIR "/vlog/types2.sv");

   const error_t expect[] = {
      {  7, "packed dimensions cannot be used with this type" },
      {  8, "packed dimensions cannot be used with this type" },
      {  9, "packed dimensions cannot be used with this type" },
      { 10, "member 'v' of a packed structure cannot be an unpacked" },
      { 14, "prefix is not a struct, union, or class" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_types3)
{
   input_from_file(TESTDIR "/vlog/types3.sv");

   const error_t expect[] = {
      {  4, "too many index expressions for 'v' which has 1 dimension" },
      {  5, "too many index expressions for 'w' which has 2 dimensions" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_cast1)
{
   input_from_file(TESTDIR "/vlog/cast1.sv");

   const error_t expect[] = {
      {  5, "sorry, const casts are not supported" },
      {  7, "sorry, unpacked array types are not supported for the type "
        "of a cast" },
      {  6, "value of type 'string' is not compatible with 'int'" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_cast2)
{
   input_from_file(TESTDIR "/vlog/cast2.sv");

   const error_t expect[] = {
      { 13, "cannot cast value of type 'struct' to 'int'" },
      { 14, "cannot cast value of type 'int' to 'struct'" },
      { 15, "cannot cast value of type 'class' to 'int'" },
      { 16, "cannot cast value of type 'struct' to 'logic'" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t c = do_parse_only(V_NAMESPACE);
   vlog_check(c);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_bits2)
{
   input_from_file(TESTDIR "/vlog/bits2.sv");

   const error_t expect[] = {
      {  8, "system function '$bits' takes one argument" },
      {  9, "sorry, '$bits' is not supported for this type" },
      { 10, "sorry, '$bits' is not supported for this type" },
      { 11, "system function '$bits' takes one argument" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t c = do_parse_only(V_NAMESPACE);
   vlog_check(c);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_func4)
{
   input_from_file(TESTDIR "/vlog/func4.sv");

   const error_t expect[] = {
      {  6, "return statement in a void function cannot have an expression" },
      { 13, "return statement in a non-void function must have an expression" },
      { 31, "task 't' cannot be called from a function" },
      { 17, "function 'f' with output arguments cannot be called "
        "outside a procedural statement" },
      { 19, "void function 'v' cannot be used in an expression" },
      {  0, "'v' declared here" },
      { 20, "target cannot be assigned in a procedural block" },
      { 21, "'w' cannot be assigned in a procedural block" },
      { 22, "positional argument cannot follow an argument "
        "associated by name" },
      { 23, "'g' does not have an argument named 'y'" },
      {  0, "'g' declared here" },
      { 24, "argument 'x' already has a value" },
      { 25, "'g' argument 'z' cannot be empty as it does not "
        "have a default value" },
      {  0, "'z' declared here" },
      { 26, "ignoring result of function 'g' called as a statement" },
      { 27, "'t' is not a function" },
      {  0, "'t' declared here" },
      { 28, "sorry, arguments associated by name are not supported here" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_func5)
{
   input_from_file(TESTDIR "/vlog/func5.sv");

   const error_t expect[] = {
      {  9, "unpacked arrays with elements of this type are not" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_blockvar2)
{
   input_from_file(TESTDIR "/vlog/blockvar2.sv");

   const error_t expect[] = {
      {  4, "variable 'a' is only initialised once: declare it as static "
        "or automatic" },
      {  9, "variable 'e' is initialised each time the block is "
        "entered: declare it as static or automatic" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_array2)
{
   input_from_file(TESTDIR "/vlog/array2.sv");

   const error_t expect[] = {
      { 19, "an unpacked array is not compatible with a value which is" },
      { 23, "the type of an assignment pattern must be a structure or "
        "array" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_comb1)
{
   input_from_file(TESTDIR "/vlog/comb1.sv");

   const error_t expect[] = {
      {  4, "timing statement has no sensitivities and so will never "
        "trigger" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_check(V_MODULE);
   vlog_simp(m);

   check_expected_errors();
}
END_TEST

START_TEST(test_package2)
{
   input_from_file(TESTDIR "/vlog/package2.sv");

   const error_t expect[] = {
      { 19, "package 'p1' does not contain a declaration of 'nothere'" },
      { 32, "'Y' is imported from more than one package" },
      {  0, "first declaration of 'Y'" },
      {  0, "second declaration of 'Y'" },
      { 35, "package 'p2' does not contain a declaration of 'X'" },
      { 40, "imported name 'Y' conflicts with an earlier declaration" },
      {  0, "'Y' was previously declared here" },
      { 45, "imported name 'X' conflicts with an earlier declaration" },
      {  0, "'X' was previously declared here" },
      { 46, "package 'p1' does not contain a declaration of 'q'" },
      { 47, "no package named 'p5' in working library" },
      { 49, "'X' is not a data type" },
      {  0, "'X' declared here" },
      { 53, "package 'p1' does not contain a declaration of 'Q'" },
      { 57, "package 'p1' does not contain a declaration of 'Q'" },
      { 58, "package 'p1' does not contain a declaration of 'g'" },
      { 59, "no package named 'p5' in working library" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 4; i++)
      do_parse_only(V_PACKAGE);

   for (int i = 0; i < 6; i++)
      do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_package3)
{
   input_from_file(TESTDIR "/vlog/package3.sv");

   const error_t expect[] = {
      { 30, "data type 't' cannot be used in an expression" },
      { 38, "'K' cannot be assigned in a procedural block" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_PACKAGE);
   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_ports3)
{
   input_from_file(TESTDIR "/vlog/ports3.sv");

   const error_t expect[] = {
      {  4, "'a' cannot be assigned in a procedural block" },
      {  7, "'d' cannot be assigned in a procedural block" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_func6)
{
   input_from_file(TESTDIR "/vlog/func6.sv");

   const error_t expect[] = {
      {  4, "functions cannot contain timing controls" },
      {  5, "functions cannot contain timing controls" },
      {  7, "functions cannot contain timing controls" },
      {  8, "functions cannot contain timing controls" },
      {  3, "always_comb and always_latch procedures cannot contain timing "
         "controls" },
      {  6, "an always_ff procedure should not contain timing controls after "
         "the event control" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_timeunit1)
{
   input_from_file(TESTDIR "/vlog/timeunit1.sv");

   const error_t expect[] = {
      {  1, "invalid order of magnitude in time units declaration" },
      {  2, "the time precision cannot be larger than the time unit" },
      {  3, "the time units must be declared before any other item" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 5; i++)
      do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_ref1)
{
   input_from_file(TESTDIR "/vlog/ref1.sv");

   const error_t expect[] = {
      {  1, "net 'n' should have a data type with the values x and z" },
      {  4, "cannot assign to constant 'x'" },
      {  5, "cannot assign to constant 'x'" },
      {  7, "argument 'x' is passed by reference and cannot be the target " },
      {  7, "argument 'x' is passed by reference and cannot be used in a " },
      {  8, "the argument for 'x' must be a variable, an element of an " },
      {  8, "the argument for 'x' must be a variable, an element of an " },
      {  8, "the argument for 'x' must be a variable, an element of an " },
      {  8, "the argument for 'x' must be a variable, an element of an " },
      {  8, "cannot assign to constant 'k'" },
      {  8, "the argument for 'x' must be a variable, an element of an " },
      {  8, "the argument for 'x' must be a variable, an element of an " },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_program1)
{
   input_from_file(TESTDIR "/vlog/program1.sv");

   const error_t expect[] = {
      {  7, "a program cannot contain an always procedure" },
      {  8, "a program cannot contain a gate" },
      {  9, "a program cannot contain an instance" },
      { 12, "'other' does not match program name 'program1'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);
   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_dynarr1)
{
   input_from_file(TESTDIR "/vlog/dynarr1.sv");

   const error_t expect[] = {
      {  4, "expression is not a constant" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_check(V_MODULE);

   vlog_simp(m);
   vlog_fold(m, get_mir(), get_jit());

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_typeop1)
{
   input_from_file(TESTDIR "/vlog/typeop1.sv");

   const error_t expect[] = {
      {  7, "the result of the type operator can only be compared with "
         "another type operator" },
      {  8, "sorry, unpacked array types are not supported for the "
         "type of a cast" },
      { 10, "no visible declaration for 'nope'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_defer1)
{
   input_from_file(TESTDIR "/vlog/defer1.sv");

   const error_t expect[] = {
      {  7, "the delay of a deferred assertion must be zero" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_defer2)
{
   input_from_file(TESTDIR "/vlog/defer2.sv");

   const error_t expect[] = {
      {  8, "the action of a deferred assertion must be a call of a "
         "subroutine" },
      {  9, "the action of a deferred assertion must be a call of a "
         "subroutine" },
      { 10, "the action of a deferred assertion must be a call of a "
         "subroutine" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_blkname1)
{
   input_from_file(TESTDIR "/vlog/blkname1.sv");

   const error_t expect[] = {
      {  5, "duplicate declaration of 'a'" },
      {  7, "duplicate declaration of 'g'" },
      { 13, "duplicate declaration of 'h'" },
      { 17, "duplicate declaration of 'p'" },
      { 18, "duplicate declaration of 'w'" },
      { 22, "duplicate declaration of 'q'" },
      { 24, "duplicate declaration of 'z1'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_class4)
{
   input_from_file(TESTDIR "/vlog/class4.sv");

   do_parse_check(V_NAMESPACE);
   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   fail_if_errors();
}
END_TEST

START_TEST(test_systf1)
{
   input_from_file(TESTDIR "/vlog/systf1.sv");

   const error_t expect[] = {
      { 11, "$cast takes two arguments" },
      { 12, "cannot assign to constant 'k'" },
      { 13, "target cannot be assigned in a procedural block" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_dynarr2)
{
   input_from_file(TESTDIR "/vlog/dynarr2.sv");

   const error_t expect[] = {
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_queue1)
{
   input_from_file(TESTDIR "/vlog/queue1.sv");

   const error_t expect[] = {
      { 30, "functions cannot contain timing controls" },
      {  9, "value of type 'mailbox' is not compatible with 'int'" },
      { 10, "value of type 'integral' is not compatible with 'mailbox'" },
      { 11, "value is not compatible with the target as they are mailboxes "
        "for different types" },
      { 12, "value of type 'mailbox' is not compatible with 'semaphore'" },
      { 13, "method 'get' does not return a value and cannot be used in an "
        "expression" },
      { 14, "wrong number of arguments for method 'put'" },
      { 15, "wrong number of arguments for method 'put'" },
      { 17, "value of type 'string' is not compatible with 'int'" },
      { 18, "invalid operands for binary expression" },
      { 19, "sorry, messages with this type are not supported" },
      { 20, "target cannot be assigned in a procedural block" },
      { 22, "too many arguments for method 'new'" },
      { 23, "wrong number of arguments for method 'get'" },
      { 28, "always_comb and always_latch procedures cannot contain timing "
        "controls" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_queue2)
{
   input_from_file(TESTDIR "/vlog/queue2.sv");

   const error_t expect[] = {
      {  5, "a mailbox has no method named 'foo'" },
      {  6, "new class expression must have class type" },
      {  7, "ignoring result of method 'num' called as a statement" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_trireg2)
{
   const error_t expect[] = {
      {  2, "sorry, arrays of trireg nets are not supported" },
      {  5, "cannot disable 'w'" },
      {  8, "no visible label 'nobody'" },
      { -1, NULL }
   };
   expect_errors(expect);

   input_from_file(TESTDIR "/vlog/trireg2.sv");

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   check_expected_errors();
}
END_TEST

START_TEST(test_index1)
{
   input_from_file(TESTDIR "/vlog/index1.sv");

   const error_t expect[] = {
      {  7, "'u' cannot be indexed as it has a single bit" },
      {  9, "'a' cannot be indexed as it has a single bit" },
      { 10, "'b' cannot be indexed as it has a single bit" },
      { 11, "'c' cannot be indexed as it has a single bit" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_bind1)
{
   input_from_file(TESTDIR "/vlog/bind1.sv");

   const error_t expect[] = {
      {  9, "sorry, a bind directive in a generate block is not supported" },
      { 11, "unexpected ; while parsing bind directive, expecting one of" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);   // sub

   vlog_node_t m = do_parse_only(V_MODULE);

   vlog_node_t b0 = vlog_stmt(m, 0);
   ck_assert_int_eq(vlog_kind(b0), V_BIND);
   ck_assert_str_eq(istr(vlog_ident(vlog_value(b0))), "sub");
   ck_assert_str_eq(istr(vlog_ident2(b0)), "sub");
   ck_assert_str_eq(istr(vlog_ident(b0)), " sub sub u1 (.a(x.y[1])); ");

   vlog_node_t b1 = vlog_stmt(m, 1);
   ck_assert_str_eq(istr(vlog_ident(vlog_value(b1))), "bind1.u[2].v");
   ck_assert_int_eq(vlog_params(b1), 0);

   vlog_node_t b2 = vlog_stmt(m, 2);
   ck_assert_int_eq(vlog_params(b2), 2);
   ck_assert_str_eq(istr(vlog_ident(vlog_param(b2, 0))), "bind1.b");

   vlog_node_t n = do_parse_only(V_NAMESPACE);
   ck_assert_int_eq(vlog_decls(n), 2);
   ck_assert_str_eq(istr(vlog_ident(vlog_value(vlog_decl(n, 1)))), "bind1.u6");

   check_expected_errors();
}
END_TEST

START_TEST(test_asgnexp2)
{
   input_from_file(TESTDIR "/vlog/asgnexp2.sv");

   const error_t expect[] = {
      {  4, "an assignment cannot be used as an expression outside a" },
      {  6, "an assignment cannot be used as an expression outside a" },
      {  8, "'w2' cannot be assigned in a procedural block" },
      {  9, "sorry, an unpacked array cannot be used as a whole here" },
      { 10, "sorry, a streaming concatenation cannot be the target of an" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   vlog_node_t b = vlog_stmt(vlog_stmt(m, vlog_stmts(m) - 1), 0);
   ck_assert_int_eq(vlog_kind(b), V_SEQ_BLOCK);

   vlog_node_t v = vlog_value(vlog_stmt(b, 0));
   ck_assert_int_eq(vlog_kind(v), V_OP_ASSIGN);
   ck_assert_int_eq(vlog_subkind(v), V_ASSIGN_EQUALS);

   check_expected_errors();
}
END_TEST

START_TEST(test_pattern7)
{
   input_from_file(TESTDIR "/vlog/pattern7.sv");

   const error_t expect[] = {
      {  7, "struct or union has no field 'zz'" },
      {  8, "cannot use structure pattern key with this data type" },
      { 19, "an unpacked array is not compatible with a value which is not" },
      { 21, "an unpacked array is not compatible with a value which is not" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   vlog_node_t m = do_parse_only(V_MODULE);
   vlog_check(m);

   check_expected_errors();
}
END_TEST

START_TEST(test_nested2)
{
   input_from_file(TESTDIR "/vlog/nested2.sv");

   const error_t expect[] = {
      {  9, "sorry, a nested module cannot have type parameters" },
      { 12, "duplicate declaration of nested module 'good'" },
      { 15, "'y' is used before its declaration" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_only(V_MODULE);

   vlog_node_t s0 = vlog_stmt(m, 0);
   fail_unless(vlog_kind(s0) == V_NESTED);

   vlog_node_t good = vlog_ref(s0);
   fail_unless(vlog_kind(good) == V_MODULE);
   fail_unless(vlog_flags(good) & VLOG_F_NESTED);
   ck_assert_str_eq(istr(vlog_ident(good)), "WORK.NESTED2.GOOD");

   // One nested module and its implicit instance
   fail_unless(vlog_stmts(good) == 3);
   fail_unless(vlog_kind(vlog_stmt(good, 0)) == V_NESTED);
   fail_unless(vlog_kind(vlog_stmt(good, 2)) == V_INST_LIST);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_nettype2)
{
   input_from_file(TESTDIR "/vlog/nettype2.sv");

   const error_t expect[] = {
      { 2, "port 'a' must have an explicit net type or data type with "
        "`default_nettype none" },
      { 3, "port 'd' must have an explicit net type or data type with "
        "`default_nettype none" },
      { 3, "port 'e' must have an explicit net type or data type with "
        "`default_nettype none" },
      { 10, "port 'x' must have an explicit net type or data type with "
        "`default_nettype none" },
      { 19, "net 'r' cannot have a real type" },
      { 20, "net 's' cannot have a real type" },
      { -1, NULL }
   };
   expect_errors(expect);

   for (int i = 0; i < 3; i++)
      vlog_check(do_parse_only(V_MODULE));

   check_expected_errors();
}
END_TEST

START_TEST(test_dynarr3)
{
   input_from_file(TESTDIR "/vlog/dynarr3.sv");

   const error_t expect[] = {
      { 12, "a dynamic array is not compatible with a value which is not an "
        "array" },
      { 14, "a dynamic array is not compatible with a value which is not an "
        "array" },
      { 15, "an unpacked array cannot be an operand of this operator" },
      { 16, "a dynamic array is not compatible with a value which is not an "
        "array" },
      { 19, "a dynamic array is not compatible with a value which is not an "
        "array" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_heap1)
{
   input_from_file(TESTDIR "/vlog/heap1.sv");

   const error_t expect[] = {
      { 10, "sorry, a net declaration which waits for a change of a dynamic "
        "array or an object of a class is not supported" },
      { 11, "sorry, a port connection which waits for a change of a dynamic "
        "array or an object of a class is not supported" },
      { 13, "'d' cannot be driven by continuous assignment" },
      { 19, "a dynamic array, one of its elements or an object of a class "
        "cannot be the target of a non-blocking assignment" },
      { 20, "a dynamic array, one of its elements or an object of a class "
        "cannot be the target of a non-blocking assignment" },
      { 24, "the procedure is not resumed by a change of 'h' as it is a "
        "dynamic array or an object of a class" },
      { 33, "the procedure is not resumed by a change of 'h' as it is a "
        "dynamic array or an object of a class" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);
   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_struct4)
{
   input_from_file(TESTDIR "/vlog/struct4.sv");

   const error_t expect[] = {
      {  3, "member 'a' of a packed structure cannot have an initial value" },
      {  3, "member 'a' of a packed structure cannot have an initial value" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_class6)
{
   input_from_file(TESTDIR "/vlog/class6.sv");

   const error_t expect[] = {
      {  8, "member 'a' cannot be used here as it is not static" },
      { 17, "the declaration of 'vf' is not the same as that of the "
        "virtual method in class 'a_t'" },
      { 14, "cannot use local member 'a' of class 'a_t' here" },
      { 16, "cannot use local member 'priv' of class 'a_t' here" },
      { 25, "super.new must be the first statement in the constructor of a "
        "class" },
      { 31, "class 'w_t' does not have a body for pure method 'f'" },
      { 32, "no data type declaration for 'missing_t'" },
      { 32, "the type after extends is not a class" },
      { 33, "duplicate declaration of 'w_t'" },
      { 36, "duplicate declaration of 'x'" },
      { 38, "duplicate declaration of 'f'" },
      { 41, "class 'd_t' does not have an extern declaration of function "
        "'other'" },
      { 39, "no body for extern method 'd_t::nobody'" },
      { 42, "no declaration of class 'never_t' in this scope" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_class8)
{
   input_from_file(TESTDIR "/vlog/class8.sv");

   const error_t expect[] = {
      { 13, "cannot use local member 'a' of class 'a_t' here" },
      { 14, "cannot use protected member 'b' of class 'a_t' here" },
      { 15, "class 'a_t' has no field named 'nope'" },
      { 16, "class 'a_t' has no field named 'nofn'" },
      { 17, "cannot use local member 'priv' of class 'a_t' here" },
      { 19, "cannot create an object of virtual class 'v_t'" },
      { 20, "this can only be used in a method of a class which is not "
        "static" },
      { 21, "an object is needed to call method 'f' as it is not static" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_enum3)
{
   input_from_file(TESTDIR "/vlog/enum3.sv");

   const error_t expect[] = {
      {  3, "the value of enum name 'g' cannot have unknown bits as the type "
        "is two-state" },
      {  4, "enum name 'k' must have a value as the one before has unknown "
        "bits" },
      { 11, "a real value cannot be used as an index" },
      { 12, "a real value does not have edges" },
      { 16, "an integer value should have a cast to be assigned to 'v' which "
        "has an enumerated type" },
      { 18, "the result of the operation should have a cast to be assigned to "
        "'v' which has an enumerated type" },
      { 19, "the result of the operation should have a cast to be assigned to "
        "'v' which has an enumerated type" },
      { 20, "an integer value should have a cast to be assigned to 'v' which "
        "has an enumerated type" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_param12)
{
   input_from_file(TESTDIR "/vlog/param12.sv");

   const error_t expect[] = {
      {  2, "the value of parameter 'a' depends on the parameter itself" },
      {  4, "the value of parameter 'c' depends on the parameter itself" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_strength2)
{
   input_from_file(TESTDIR "/vlog/strength2.sv");

   const error_t expect[] = {
      {  3, "unexpected identifier while parsing drive strength, expecting "
        "one of supply0, strong0, pull0, weak0, highz0, supply1, strong1, "
        "pull1, weak1 or highz1" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   fail_unless(vlog_kind(m) == V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_noval1)
{
   input_from_file(TESTDIR "/vlog/noval1.sv");

   const error_t expect[] = {
      {  6, "method 'put' is called for an expression which does not have a "
        "value" },
      {  5, "block 'blk' cannot be used in an expression" },
      {  6, "method 'put' does not return a value and cannot be used in an "
        "expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);
   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_void2)
{
   input_from_file(TESTDIR "/vlog/void2.sv");

   const error_t expect[] = {
      {  2, "sorry, a void member of a tagged union is not supported" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_pprecur1)
{
   input_from_file(TESTDIR "/vlog/pprecur1.v");

   const error_t expect[] = {
      {  9, "the text of macro 'M1' uses the macro itself" },
      { 10, "the text of macro 'A' uses the macro itself" },
      { -1, NULL }
   };
   expect_errors(expect);

   LOCAL_TEXT_BUF tb = tb_new();
   vlog_preprocess(tb, false);

   check_expected_errors();
}
END_TEST

START_TEST(test_class7)
{
   input_from_file(TESTDIR "/vlog/class7.sv");

   const error_t expect[] = {
      { 11, "expected 1 argument for 'a_t::new' but have 0" },
      { 17, "expected 1 argument for 'a_t::new' but have 0" },
      { 18, "expected 1 argument for 'a_t::new' but have 2" },
      { 20, "value of type 'a_t' is not compatible with 'b_t'" },
      { 21, "value of type 'class' is not compatible with 'int'" },
      { 22, "invalid operands for binary expression" },
      { 23, "expected 0 arguments for 'a_t::f' but have 1" },
      { 24, "void function 'a_t::f' cannot be used in an expression" },
      { 25, "invalid operands for binary expression" },
      { 27, "invalid operands for binary expression" },
      { 28, "value of type 'class' is not compatible with 'struct'" },
      { 29, "value of type 'struct' is not compatible with 'class'" },
      { 30, "value of type 'class' is not compatible with 'string'" },
      { 31, "value of type 'class' cannot be indexed" },
      { 32, "named event 'e' cannot be used in this context" },
      { 33, "sorry, a named event in an object of a class cannot be "
        "triggered with ->>" },
      { 34, "the target of an event trigger must be a named event" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_class5)
{
   input_from_file(TESTDIR "/vlog/class5.sv");

   const error_t expect[] = {
      { 18, "invalid operands for binary expression" },
      { 19, "value of type 'b' is not compatible with 'c'" },
      { 20, "value of type 'b' is not compatible with 'c'" },
      { 21, "value of type 'integral' is not compatible with 'class'" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_real2)
{
   input_from_file(TESTDIR "/vlog/real2.sv");

   const error_t expect[] = {
      {  8, "value of type 'real' cannot be used in a concatenation" },
      {  9, "array with 3 elements is not compatible with an array with 2" },
      { 10, "the elements of the arrays have different types" },
      { 11, "an unpacked array is not compatible with a value which is not" },
      { 12, "too many index expressions for 'a' which has 1 dimension" },
      { 13, "value of type 'struct' is not compatible with 'real'" },
      { 14, "invalid operands for binary expression" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);

   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_let1)
{
   input_from_file(TESTDIR "/vlog/let1.sv");

   const error_t expect[] = {
      { 10, "missing argument 'b' of let expression 'mx'" },
      { 11, "let expression 'mx' has only 2 arguments" },
      { 12, "let expression 'mx' does not have an argument named 'c'" },
      { 13, "sorry, this argument of let expression 'sel' must be th"
        "e name of an object" },
      { 14, "sorry, let expression 't' can only be used in a concurr"
        "ent assertion" },
      { 15, "sorry, let expression 'fw' can only be used in a concur"
        "rent assertion" },
      { 16, "let expression 'mx' cannot be used as a statement" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_randomize1)
{
   input_from_file(TESTDIR "/vlog/randomize1.sv");

   const error_t expect[] = {
      {  5, "argument of randomize must be the name of a variable" },
      {  6, "sorry, variables of this type cannot be randomized" },
      {  7, "argument of randomize must have an integral type" },
      {  8, "argument of randomize must have an integral type" },
      {  9, "argument of randomize must be the name of a variable" },
      { 10, "argument of randomize must be the name of a variable" },
      { 11, "sorry, randomize with constraints is not supported" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_dynarr4)
{
   input_from_file(TESTDIR "/vlog/dynarr4.sv");

   const error_t expect[] = {
      { 24, "method 'push_back' can only be used with a queue" },
      { 25, "expected 1 argument for method 'push_back' but have 0" },
      { 26, "an array has no method named 'nope'" },
      { 28, "method 'push_back' can only be used with a queue" },
      { 33, "$ can only be used in the index of a queue" },
      { 13, "a slice of a dynamic array or queue cannot be the target of" },
      { 14, "the elements of the arrays have different types" },
      { 15, "the elements of the arrays have different types" },
      { 16, "a dynamic array is not compatible with a value which is not an" },
      { 17, "a dynamic array can only be created for a variable which is a" },
      { 18, "an unpacked array cannot be an operand of this operator" },
      { 19, "sorry, a dynamic array cannot be used as a whole here" },
      { 20, "the elements of the arrays have different types" },
      { 21, "a dynamic array is not compatible with a value which is not an" },
      { 22, "the elements of a dynamic array or queue can only be given by" },
      { 23, "value of type 'integral' is not compatible with 'string'" },
      { 27, "sorry, a dynamic array cannot be used as a whole here" },
      { 31, "a dynamic array, one of its elements or an object of a class" },
      { 32, "a dynamic array, one of its elements or an object of a class" },
      { 34, "target cannot be driven by continuous assignment" },
      { 35, "sorry, a dynamic array cannot be used as a whole here" },
      { 36, "the elements of the arrays have different types" },
      { 37, "foreach loop has 3 variables but 'q' only has 2 dimensions" },
      { 39, "sorry, dynamic arrays and queues are not supported in a" },
      { 40, "sorry, dynamic arrays and queues are not supported in a" },
      { 41, "sorry, dynamic arrays and queues are not supported in a" },
      { 43, "target cannot be driven by continuous assignment" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = vlog_parse();
   fail_if(m == NULL);

   vlog_check(m);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_dpi1)
{
   input_from_file(TESTDIR "/vlog/dpi1.sv");

   const error_t expect[] = {
      { 3, "sorry, 'other' cannot be called from C as the export of" },
      { 9, "argument 'a' of an imported function cannot be passed by" },
      { 10, "expected \"DPI-C\" but found \"XYZ\"" },
      { 11, "expected \"DPI-C\" but found \"DPI\"" },
      { 12, "sorry, 't' cannot be called from C as the export of functions" },
      { 15, "functions cannot be imported here" },
      { 20, "functions cannot be imported here" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_check(do_parse_only(V_PACKAGE));
   vlog_check(do_parse_only(V_MODULE));

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_dpi2)
{
   input_from_file(TESTDIR "/vlog/dpi2.sv");

   const error_t expect[] = {
      { 11, "result of imported function 'bad1' cannot have this type" },
      { 12, "argument 'a' of an imported function cannot have this type" },
      { 16, "net 'w' cannot have chandle type" },
      { 23, "value of type 'integral' is not compatible with 'chandle'" },
      { 24, "value of type 'chandle' is not compatible with 'int'" },
      { 25, "invalid operands for binary expression" },
      { 26, "a chandle cannot be the target of an assignment operator" },
      { 27, "ignoring result of function 'add' called as a statement" },
      { 27, "expected 2 arguments for 'add' but have 3" },
      { 29, "target cannot be assigned in a procedural block" },
      { 30, "value of type 'chandle' cannot be used in a concatenation" },
      { 30, "value of type 'chandle' cannot be used in a concatenation" },
      { 32, "a chandle cannot be the target of a continuous assignment" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_check(V_PACKAGE);
   do_parse_check(V_MODULE);

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_assoc1)
{
   input_from_file(TESTDIR "/vlog/assoc1.sv");

   const error_t expect[] = {
      { 18, "value of type 'integral' cannot be the index of an associative "
        "array with an index of type 'string'" },
      { 19, "value of type 'real' cannot be the index of an associative array "
        "with an index of type 'int'" },
      { 20, "value of type 'int' cannot be the index of an associative array "
        "with an index of type 'string'" },
      { 20, "the argument for method 'first' must have the type of the index" },
      { 21, "a foreach loop cannot be used with a wildcard index" },
      { 22, "an associative array is not compatible with an array of another "
        "kind" },
      { 23, "the associative arrays have indexes of different types" },
      { 24, "a dynamic array can only be created for a variable which is a "
        "dynamic array" },
      { 25, "an associative array does not have slices" },
      { 26, "target cannot be assigned in a procedural block" },
      { 27, "the elements of a dynamic array or queue can only be given by "
        "position" },
      { 28, "a dynamic array is not compatible with a value which is not an "
        "array" },
      { 29, "a dynamic array, one of its elements or an object of a class "
        "cannot be the target of a non-blocking assignment" },
      { 30, "sorry, system function '$high' is not supported for an "
        "associative array" },
      { 31, "the associative arrays have indexes of different types" },
      { 32, "an associative array is not compatible with an array of another "
        "kind" },
      { -1, NULL }
   };
   expect_errors(expect);

   vlog_node_t m = do_parse_check(V_MODULE);

   // Type of the index
   vlog_node_t d0 = vlog_decl(m, 0);
   fail_unless(vlog_kind(d0) == V_VAR_DECL);
   fail_unless(vlog_ranges(d0) == 1);

   vlog_node_t r0 = vlog_range(d0, 0);
   fail_unless(vlog_kind(r0) == V_DIMENSION);
   fail_unless(vlog_subkind(r0) == V_DIM_ASSOC);
   fail_unless(vlog_kind(vlog_type(r0)) == V_DATA_TYPE);
   fail_unless(vlog_subkind(vlog_type(r0)) == DT_STRING);

   vlog_node_t d3 = vlog_decl(m, 3);
   fail_unless(vlog_subkind(vlog_range(d3, 0)) == V_DIM_ASSOC);
   fail_if(vlog_has_type(vlog_range(d3, 0)));

   fail_unless(vlog_parse() == NULL);

   check_expected_errors();
}
END_TEST

START_TEST(test_assoc2)
{
   input_from_file(TESTDIR "/vlog/assoc2.sv");

   const error_t expect[] = {
      { 4, "sorry, associative arrays with an index of this type are not "
        "supported" },
      { 7, "method 'push_back' can only be used with a queue" },
      { 8, "method 'first' cannot be used with an associative array which has "
        "a wildcard index" },
      { 9, "method 'sort' cannot be used with an associative array" },
      { 10, "expected 1 argument for method 'exists' but have 0" },
      { 11, "expected 1 argument for method 'exists' but have 2" },
      { 12, "each element in the assignment pattern of an associative array "
        "must have an index" },
      { 12, "each element in the assignment pattern of an associative array "
        "must have an index" },
      { 13, "an array has no method named 'foo'" },
      { 14, "the index of an associative array with a wildcard index cannot be "
        "used here" },
      { 15, "$ can only be used in the index of a queue" },
      { 16, "an array has no method named 'exists'" },
      { 17, "unexpected + while parsing subroutine call statement, expecting "
        "one of . or )" },
      { 21, "sorry, dynamic arrays, queues and associative arrays are not "
        "supported here" },
      { -1, NULL }
   };
   expect_errors(expect);

   do_parse_only(V_MODULE);
   do_parse_only(V_MODULE);

   check_expected_errors();
}
END_TEST

static int64_t sign_extend(uint64_t value, int size)
{
   return size == 64 ? (int64_t)value
      : (int64_t)(value << (64 - size)) >> (64 - size);
}

START_TEST(test_vec_ops)
{
   // Compare the arithmetic of vectors with that of the C compiler

   static const int sizes[] = { 1, 3, 8, 31, 32, 33, 63, 64 };

   srand(1);

   for (int i = 0; i < ARRAY_LEN(sizes); i++) {
      const int size = sizes[i];
      const uint64_t mask = ~UINT64_C(0) >> (64 - size);

      for (int j = 0; j < 500; j++) {
         uint64_t a = 0, b = 0;
         for (int k = 0; k < 5; k++) {
            a = a << 15 ^ rand();
            b = b << 15 ^ rand();
         }

         if (j % 4 == 1) b = a;
         if (j % 4 == 2) b = j % 7;
         if (j % 32 == 3) a = 0;
         if (j % 32 == 7) a = mask;

         a &= mask;
         b &= mask;

         const int64_t sa = sign_extend(a, size), sb = sign_extend(b, size);

         ck_assert_int_eq(vec2_lt(size, &a, &b), a < b);
         ck_assert_int_eq(vec2_le(size, &a, &b), a <= b);
         ck_assert_int_eq(vec2_gt(size, &a, &b), a > b);
         ck_assert_int_eq(vec2_ge(size, &a, &b), a >= b);
         ck_assert_int_eq(vec2_slt(size, &a, &b), sa < sb);
         ck_assert_int_eq(vec2_sle(size, &a, &b), sa <= sb);
         ck_assert_int_eq(vec2_sgt(size, &a, &b), sa > sb);
         ck_assert_int_eq(vec2_sge(size, &a, &b), sa >= sb);
         ck_assert_int_eq(vec2_not(size, &a), a == 0);
         ck_assert_int_eq(vec2_and1(size, &a), a == mask);
         ck_assert_int_eq(vec2_or1(size, &a), a != 0);
         ck_assert_int_eq(vec2_xor1(size, &a), __builtin_parityll(a));

#define CHECK(op, expect) do {                          \
            uint64_t r = a;                             \
            op(size, &r, &b);                           \
            ck_assert_uint_eq(r & mask, (expect) & mask);  \
         } while (0)

         CHECK(vec2_add, a + b);
         CHECK(vec2_sub, a - b);
         CHECK(vec2_mul, a * b);
         CHECK(vec2_and2, a & b);
         CHECK(vec2_or2, a | b);
         CHECK(vec2_xor2, a ^ b);

         if (b != 0) {
            CHECK(vec2_div, a / b);
            CHECK(vec2_mod, a % b);
            if (sb != -1) {
               CHECK(vec2_sdiv, (uint64_t)(sa / sb));
               CHECK(vec2_smod, (uint64_t)(sa % sb));
            }
         }
#undef CHECK
      }
   }
}
END_TEST

START_TEST(test_vec_wide)
{
   // The same for vectors of more than one word where the result follows
   // from that of the narrow ones

   static const int sizes[] = { 65, 100, 127, 128, 200 };

   for (int i = 0; i < ARRAY_LEN(sizes); i++) {
      const int size = sizes[i], nwords = (size + 63) / 64;
      const uint64_t top = ~UINT64_C(0) >> (-size & 63);

      uint64_t zero[4] = {}, one[4] = { 1 }, ones[4] = {}, a[4];
      for (int j = 0; j < nwords; j++)
         ones[j] = j == nwords - 1 ? top : ~UINT64_C(0);

      ck_assert_int_eq(vec2_and1(size, ones), 1);
      ck_assert_int_eq(vec2_and1(size, one), 0);
      ck_assert_int_eq(vec2_not(size, zero), 1);
      ck_assert_int_eq(vec2_not(size, ones), 0);

      ck_assert_int_eq(vec2_gt(size, ones, one), 1);
      ck_assert_int_eq(vec2_sgt(size, ones, one), 0);
      ck_assert_int_eq(vec2_slt(size, ones, zero), 1);
      ck_assert_int_eq(vec2_sgt(size, one, ones), 1);
      ck_assert_int_eq(vec2_sge(size, one, one), 1);

      // The highest bit only
      uint64_t high[4] = {};
      high[nwords - 1] = top ^ (top >> 1);
      ck_assert_int_eq(vec2_slt(size, high, ones), 1);
      ck_assert_int_eq(vec2_lt(size, high, ones), 1);

      memcpy(a, ones, sizeof(a));
      vec2_and2(size, a, one);
      ck_assert_int_eq(memcmp(a, one, sizeof(a)), 0);

      memcpy(a, ones, sizeof(a));
      vec2_add(size, a, one);
      for (int j = 0; j < nwords; j++)
         ck_assert_uint_eq(a[j] & (j == nwords - 1 ? top : ~UINT64_C(0)), 0);

      // Shift by more than the size
      const uint64_t much[1] = { size + 1 };
      memcpy(a, ones, sizeof(a));
      vec2_shr(size, a, 64, much);
      ck_assert_int_eq(memcmp(a, zero, sizeof(a)), 0);

      // Division by zero and by X
      uint64_t b[4] = {};
      memcpy(a, one, sizeof(a));
      vec4_sdiv(size, a, b, zero, zero);
      for (int j = 0; j < size; j++)
         ck_assert((a[j / 64] >> (j % 64) & 1) && (b[j / 64] >> (j % 64) & 1));

      memcpy(a, one, sizeof(a));
      memset(b, '\0', sizeof(b));
      vec4_smod(size, a, b, one, one);
      for (int j = 0; j < size; j++)
         ck_assert((a[j / 64] >> (j % 64) & 1) && (b[j / 64] >> (j % 64) & 1));

      ck_assert_int_eq(vec4_logand(size, zero, zero, one, one), LOGIC_0);
      ck_assert_int_eq(vec4_logand(size, one, zero, one, one), LOGIC_X);
      ck_assert_int_eq(vec4_logand(size, one, zero, ones, zero), LOGIC_1);
      ck_assert_int_eq(vec4_logor(size, one, zero, one, one), LOGIC_1);
      ck_assert_int_eq(vec4_logor(size, zero, zero, one, one), LOGIC_X);
      ck_assert_int_eq(vec4_logor(size, zero, zero, zero, zero), LOGIC_0);
   }
}
END_TEST

Suite *get_vlog_tests(void)
{
   Suite *s = suite_create("vlog");

   TCase *tc = nvc_unit_test();
   tcase_add_test(tc, test_dff);
   tcase_add_test(tc, test_simple_sem);
   tcase_add_test(tc, test_ports1);
   tcase_add_test(tc, test_ports2);
   tcase_add_test(tc, test_parse1);
   tcase_add_test(tc, test_number1);
   tcase_add_test(tc, test_number2);
   tcase_add_test(tc, test_pp1);
   tcase_add_test(tc, test_empty1);
   tcase_add_test(tc, test_timescale1);
   tcase_add_test(tc, test_gate1);
   tcase_add_test(tc, test_pp2);
   tcase_add_test(tc, test_specify1);
   tcase_add_test(tc, test_udp1);
   tcase_add_test(tc, test_implicit1);
   tcase_add_test(tc, test_struct1);
   tcase_add_test(tc, test_struct2);
   tcase_add_test(tc, test_enum1);
   tcase_add_test(tc, test_enum2);
   tcase_add_test(tc, test_union1);
   tcase_add_test(tc, test_param1);
   tcase_add_test(tc, test_param2);
   tcase_add_test(tc, test_pp3);
   tcase_add_test(tc, test_concat1);
   tcase_add_test(tc, test_pp4);
   tcase_add_test(tc, test_casename);
   tcase_add_test(tc, test_const1);
   tcase_add_test(tc, test_case1);
   tcase_add_test(tc, test_case2);
   tcase_add_test(tc, test_direct1);
   tcase_add_test(tc, test_string1);
   tcase_add_test(tc, test_generate1);
   tcase_add_test(tc, test_tfcall1);
   tcase_add_test(tc, test_tfcall2);
   tcase_add_test(tc, test_attr1);
   tcase_add_test(tc, test_initial1);
   tcase_add_test(tc, test_nets1);
   tcase_add_test(tc, test_keywords);
   tcase_add_test(tc, test_error1);
   tcase_add_test(tc, test_pp5);
   tcase_add_test(tc, test_integers1);
   tcase_add_test(tc, test_pp6);
   tcase_add_test(tc, test_label1);
   tcase_add_test(tc, test_href1);
   tcase_add_test(tc, test_package1);
   tcase_add_test(tc, test_class1);
   tcase_add_test(tc, test_class2);
   tcase_add_test(tc, test_class3);
   tcase_add_test(tc, test_namespace1);
   tcase_add_test(tc, test_real1);
   tcase_add_test(tc, test_simp1);
   tcase_add_test(tc, test_lower1);
   tcase_add_test(tc, test_pp7);
   tcase_add_test(tc, test_pp8);
   tcase_add_test(tc, test_generate2);
   tcase_add_test(tc, test_pp9);
   tcase_add_test(tc, test_const2);
   tcase_add_test(tc, test_pp10);
   tcase_add_test(tc, test_pp11);
   tcase_add_test(tc, test_simp2);
   tcase_add_test(tc, test_lower2);
   tcase_add_test(tc, test_lower3);
   tcase_add_test(tc, test_force1);
   tcase_add_test(tc, test_constfunc1);
   tcase_add_test(tc, test_pp12);
   tcase_add_test(tc, test_pp13);
   tcase_add_test(tc, test_pp14);
   tcase_add_test(tc, test_href2);
   tcase_add_test(tc, test_href3);
   tcase_add_test(tc, test_constfunc2);
   tcase_add_test(tc, test_disable1);
   tcase_add_test(tc, test_issue1596);
   tcase_add_test(tc, test_issue1678);
   tcase_add_test(tc, test_pp15);
   tcase_add_test(tc, test_prop1);
   tcase_add_test(tc, test_always1);
   tcase_add_test(tc, test_pattern1);
   tcase_add_test(tc, test_pp16);
   tcase_add_test(tc, test_pp17);
   tcase_add_test(tc, test_number3);
   tcase_add_test(tc, test_pp18);
   tcase_add_test(tc, test_pp19);
   tcase_add_test(tc, test_unsupp1);
   tcase_add_test(tc, test_hiercall1);
   tcase_add_test(tc, test_constvar1);
   tcase_add_test(tc, test_loop1);
   tcase_add_test(tc, test_incdec2);
   tcase_add_test(tc, test_inside2);
   tcase_add_test(tc, test_types2);
   tcase_add_test(tc, test_types3);
   tcase_add_test(tc, test_cast1);
   tcase_add_test(tc, test_cast2);
   tcase_add_test(tc, test_bits2);
   tcase_add_test(tc, test_func4);
   tcase_add_test(tc, test_func5);
   tcase_add_test(tc, test_blockvar2);
   tcase_add_test(tc, test_array2);
   tcase_add_test(tc, test_comb1);
   tcase_add_test(tc, test_package2);
   tcase_add_test(tc, test_package3);
   tcase_add_test(tc, test_ports3);
   tcase_add_test(tc, test_func6);
   tcase_add_test(tc, test_timeunit1);
   tcase_add_test(tc, test_ref1);
   tcase_add_test(tc, test_program1);
   tcase_add_test(tc, test_typeop1);
   tcase_add_test(tc, test_defer1);
   tcase_add_test(tc, test_defer2);
   tcase_add_test(tc, test_dynarr1);
   tcase_add_test(tc, test_blkname1);
   tcase_add_test(tc, test_class4);
   tcase_add_test(tc, test_systf1);
   tcase_add_test(tc, test_dynarr2);
   tcase_add_test(tc, test_queue1);
   tcase_add_test(tc, test_queue2);
   tcase_add_test(tc, test_index1);
   tcase_add_test(tc, test_trireg2);
   tcase_add_test(tc, test_bind1);
   tcase_add_test(tc, test_asgnexp2);
   tcase_add_test(tc, test_pattern7);
   tcase_add_test(tc, test_nested2);
   tcase_add_test(tc, test_nettype2);
   tcase_add_test(tc, test_prop2);
   tcase_add_test(tc, test_prop3);
   tcase_add_test(tc, test_dynarr3);
   tcase_add_test(tc, test_heap1);
   tcase_add_test(tc, test_struct4);
   tcase_add_test(tc, test_class5);
   tcase_add_test(tc, test_real2);
   tcase_add_test(tc, test_let1);
   tcase_add_test(tc, test_randomize1);
   tcase_add_test(tc, test_dynarr4);
   tcase_add_test(tc, test_dpi1);
   tcase_add_test(tc, test_dpi2);
   tcase_add_test(tc, test_assoc1);
   tcase_add_test(tc, test_assoc2);
   tcase_add_test(tc, test_prop4);
   tcase_add_test(tc, test_fname1);
   tcase_add_test(tc, test_class6);
   tcase_add_test(tc, test_class7);
   tcase_add_test(tc, test_class8);
   tcase_add_test(tc, test_enum3);
   tcase_add_test(tc, test_param12);
   tcase_add_test(tc, test_strength2);
   tcase_add_test(tc, test_noval1);
   tcase_add_test(tc, test_void2);
   tcase_add_test(tc, test_pprecur1);
   tcase_add_test(tc, test_vec_ops);
   tcase_add_test(tc, test_vec_wide);
   suite_add_tcase(s, tc);

   return s;
}
