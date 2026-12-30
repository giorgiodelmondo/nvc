//
//  Copyright (C) 2023  Nick Gasson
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
#include "ident.h"
#include "jit/jit.h"
#include "phase.h"
#include "rt/model.h"
#include "scan.h"
#include "tcl/tcl-shell.h"

START_TEST(test_sanity)
{
   tcl_shell_t *sh = shell_new(NULL, NULL, NULL);

   const char *result = NULL;
   fail_unless(shell_eval(sh, "expr 1 + 2", &result));
   ck_assert_str_eq(result, "3");

   fail_unless(shell_eval(sh, "set tcl_interactive", &result));
   ck_assert_str_eq(result, "0");

   fail_unless(shell_eval(sh, "set argv0", &result));
   ck_assert_str_eq(result, "nvc");

   fail_unless(shell_eval(sh, "set argc", &result));
   ck_assert_str_eq(result, "0");

   fail_unless(shell_eval(sh, "set argv", &result));
   ck_assert_str_eq(result, "");

   shell_free(sh);
}
END_TEST

START_TEST(test_examine1)
{
   const error_t expect[] = {
      { -1, NULL }
   };
   expect_errors(expect);

   const char *result = NULL;

   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();
   jit_t *j = jit_new(ur, mc);

   input_from_file(TESTDIR "/shell/examine1.vhd");

   tree_t arch = parse_check_and_simplify(T_ENTITY, T_ARCH);

   rt_model_t *m = model_new(j, NULL);

   object_t *tops[1] = { tree_to_object(arch) };
   tree_t top = elab(tops, 1, j, ur, mc, NULL, NULL, m);
   fail_if(top == NULL);

   tcl_shell_t *sh = shell_new(top, j, m);
   shell_reset(sh);

   const char *tests[][2] = {
      { "/x", "5" },
      { "-binary /x", "00000000000000000000000000000101" },
      { "-hex /x", "0x5" },
      { "/x /y", "5 -2147483648" },
      { "-radix hex /y", "0x80000000" },
      { "/a", "'1'" },
      { "/b", "\"01XU\"" },
      { "-hex /b", "\"01XU\"" },   // TODO
      { "/s", "\"hello\"" },
      { "/v", "(FOO, BAR, BAZ)" },
      { "/p", "42000000 FS" },
      { "/ss", "('a', NUL)" },
      { "/n /m", "200 -3" },
      { "x", "5" },
      { "/examine1/x examine1/m", "5 -3" },
      { "/EXAMINE1/v(2)", "BAR" },
   };

   for (int i = 0; i < ARRAY_LEN(tests); i++) {
      char script[128];
      checked_sprintf(script, ARRAY_LEN(script), "examine %s", tests[i][0]);

      shell_eval(sh, script, &result);
      ck_assert_msg(strcmp(result, tests[i][1]) == 0,
                    "'%s' ==> '%s' (expected '%s')", script, result,
                    tests[i][1]);
   }

   shell_free(sh);
   model_free(m);
   jit_free(j);

   check_expected_errors();
}
END_TEST

static void stdout_handler(const char *buf, size_t nchars, void *ctx)
{
   int *state = ctx;
   ck_assert_str_eq(buf, "hello, world!\n");
   ck_assert_int_eq(nchars, 14);
   (*state)++;
}

static void stderr_handler(const char *buf, size_t nchars, void *ctx)
{
   // Error stream is unbuffered
   int *state = ctx;
   if ((*state)++ == 1) {
      ck_assert_str_eq(buf, "error");
      ck_assert_int_eq(nchars, 5);
   }
   else {
      ck_assert_str_eq(buf, "\n");
      ck_assert_int_eq(nchars, 1);
   }
}

START_TEST(test_redirect)
{
   tcl_shell_t *sh = shell_new(NULL, NULL, NULL);

   int state = 0;
   shell_handler_t handler = {
      .stdout_write = stdout_handler,
      .stderr_write = stderr_handler,
      .context = &state,
   };
   shell_set_handler(sh, &handler);

   const char *result = NULL;
   fail_unless(shell_eval(sh, "puts \"hello, world!\"", &result));
   ck_assert_str_eq(result, "");

   ck_assert_int_eq(state, 1);

   fail_unless(shell_eval(sh, "puts stderr error", &result));
   ck_assert_str_eq(result, "");

   ck_assert_int_eq(state, 3);

   shell_free(sh);
}
END_TEST

static void exit_handler(int status, void *ctx)
{
   ck_assert_int_eq(status, 5);
}

START_TEST(test_exit)
{
   tcl_shell_t *sh = shell_new(NULL, NULL, NULL);

   shell_handler_t handler = {
      .exit = exit_handler
   };
   shell_set_handler(sh, &handler);

   const char *result = NULL;
   fail_unless(shell_eval(sh, "exit -code 5", &result));

   ck_abort_msg("should have exited");
}
END_TEST

static void force1_stdout_handler(const char *buf, size_t nchars, void *user)
{
   static const char *expect[] = {
      "force ", "/x", " ", "'1'", "\n",
      "force ", "/y", " ", "42", "\n",
      "force ", "/z", " ", "\"110\"", "\n"
   };

   int *state = user;
   ck_assert_int_lt(*state, ARRAY_LEN(expect));
   ck_assert_int_eq(nchars, strlen(expect[*state]));
   ck_assert_mem_eq(buf, expect[*state], nchars);

   (*state)++;
}

START_TEST(test_force1)
{
   const error_t expect[] = {
      { LINE_INVALID, "expected 3 elements for signal /z but have 5" },
      { LINE_INVALID, "value '11' is not valid for type BIT" },
      { LINE_INVALID, "signal /x is not forced" },
      { -1, NULL }
   };
   expect_errors(expect);

   input_from_file(TESTDIR "/shell/force1.vhd");

   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();
   jit_t *j = jit_new(ur, mc);

   tree_t arch = parse_check_and_simplify(T_ENTITY, T_ARCH);

   rt_model_t *m = model_new(j, NULL);

   object_t *tops[1] = { tree_to_object(arch) };
   tree_t top = elab(tops, 1, j, ur, mc, NULL, NULL, m);
   fail_if(top == NULL);

   tcl_shell_t *sh = shell_new(top, j, m);
   shell_reset(sh);

   int state = 0;
   shell_handler_t handler = {
      .stdout_write = force1_stdout_handler,
      .context = &state
   };
   shell_set_handler(sh, &handler);

   const char *result = NULL;

   shell_eval(sh, "run 1 ns", &result);
   ck_assert_str_eq(result, "");

   shell_eval(sh, "force /x '1'", &result);
   ck_assert_str_eq(result, "");
   shell_eval(sh, "examine /x", &result);
   ck_assert_str_eq(result, "'1'");

   shell_eval(sh, "force /y 42", &result);
   ck_assert_str_eq(result, "");
   shell_eval(sh, "examine /y", &result);
   ck_assert_str_eq(result, "42");

   shell_eval(sh, "force /z \"110\"", &result);
   ck_assert_str_eq(result, "");
   shell_eval(sh, "examine /z", &result);
   ck_assert_str_eq(result, "\"110\"");

   shell_eval(sh, "force", &result);
   ck_assert_str_eq(result, "");
   ck_assert_int_eq(state, 15);

   shell_eval(sh, "run 1 ns", &result);
   ck_assert_str_eq(result, "");

   fail_if(shell_eval(sh, "force /z \"11011\"", &result));
   fail_if(shell_eval(sh, "force /x {11}", &result));

   shell_eval(sh, "noforce /x", &result);
   ck_assert_str_eq(result, "");
   shell_eval(sh, "examine /x", &result);
   ck_assert_str_eq(result, "'0'");

   shell_eval(sh, "run 1 ns", &result);
   ck_assert_str_eq(result, "");

   shell_eval(sh, "noforce *", &result);
   ck_assert_str_eq(result, "");
   shell_eval(sh, "examine /y /z", &result);
   ck_assert_str_eq(result, "55 {\"001\"}");

   shell_eval(sh, "noforce /x", &result);

   shell_eval(sh, "run", &result);
   ck_assert_str_eq(result, "");

   shell_free(sh);
   model_free(m);
   jit_free(j);

   check_expected_errors();
}
END_TEST

static void force2_stdout_handler(const char *buf, size_t nchars, void *user)
{
   text_buf_t *tb = user;
   tb_catn(tb, buf, nchars);
}

START_TEST(test_force2)
{
   input_from_file(TESTDIR "/shell/force2.vhd");

   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();
   jit_t *j = jit_new(ur, mc);

   tree_t arch = parse_check_and_simplify(T_ENTITY, T_ARCH);

   rt_model_t *m = model_new(j, NULL);

   object_t *tops[1] = { tree_to_object(arch) };
   tree_t top = elab(tops, 1, j, ur, mc, NULL, NULL, m);
   fail_if(top == NULL);

   tcl_shell_t *sh = shell_new(top, j, m);
   shell_reset(sh);

   text_buf_t *tb = tb_new();
   shell_handler_t handler = {
      .stdout_write = force2_stdout_handler,
      .context = tb
   };
   shell_set_handler(sh, &handler);

   const char *result = NULL;

   // Arrays forced in part are listed by element
   fail_unless(shell_eval(sh, "force /m(1) \"10\"", &result));
   fail_unless(shell_eval(sh, "force /m(3) \"11\"", &result));
   fail_unless(shell_eval(sh, "examine /m(1) /m(2)", &result));
   ck_assert_str_eq(result, "{\"10\"} {\"00\"}");

   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb), "force /m(1) \"10\"\nforce /m(3) \"11\"\n");

   // Arrays of arrays cannot be printed as a whole
   tb_rewind(tb);
   fail_unless(shell_eval(sh, "force /m(0) \"01\"", &result));
   fail_unless(shell_eval(sh, "force /m(2) \"01\"", &result));
   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb), "force /m(0) \"01\"\nforce /m(1) \"10\"\n"
                    "force /m(2) \"01\"\nforce /m(3) \"11\"\n");

   tb_rewind(tb);
   fail_unless(shell_eval(sh, "noforce /m(1) /m(2)", &result));
   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb), "force /m(0) \"01\"\nforce /m(3) \"11\"\n");

   tb_rewind(tb);
   fail_unless(shell_eval(sh, "noforce *", &result));
   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb), "");

   tb_free(tb);
   shell_free(sh);
   model_free(m);
   jit_free(j);

   fail_if_errors();
}
END_TEST

START_TEST(test_force3)
{
   const error_t expect[] = {
      { LINE_INVALID, "value '01' has no time" },
      { LINE_INVALID, "signal /m(3) is not forced" },
      { -1, NULL }
   };
   expect_errors(expect);

   input_from_file(TESTDIR "/shell/force2.vhd");

   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();
   jit_t *j = jit_new(ur, mc);

   tree_t arch = parse_check_and_simplify(T_ENTITY, T_ARCH);

   rt_model_t *m = model_new(j, NULL);

   object_t *tops[1] = { tree_to_object(arch) };
   tree_t top = elab(tops, 1, j, ur, mc, NULL, NULL, m);
   fail_if(top == NULL);

   tcl_shell_t *sh = shell_new(top, j, m);
   shell_reset(sh);

   text_buf_t *tb = tb_new();
   shell_handler_t handler = {
      .stdout_write = force2_stdout_handler,
      .context = tb
   };
   shell_set_handler(sh, &handler);

   const char *result = NULL;

   // Values at later times are listed with the elements forced now
   fail_unless(shell_eval(sh, "run 2 ns", &result));
   fail_unless(shell_eval(sh, "force /m(0) \"11\"", &result));
   fail_unless(shell_eval(sh, "force /m(1) \"10\" 0 \"01\" 1500 ps "
                          "\"11\" {2 us} -cancel 1 ms", &result));
   fail_unless(shell_eval(sh, "force /m(2)(1) '1' {3 ns} '0' 4ns "
                          "-repeat 5 ns", &result));
   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb),
                    "force /m(0) \"11\"\n"
                    "force /m(1) \"10\", \"01\" at 3500 ps, "
                    "\"11\" at 2002 ns, cancel at 1000002 ns\n"
                    "force /m(2)(1) '1' at 5 ns, '0' at 6 ns, repeat 5 ns\n");

   tb_rewind(tb);
   fail_unless(shell_eval(sh, "run 6 ns", &result));
   fail_unless(shell_eval(sh, "examine /m(1) /m(2)(1)", &result));
   ck_assert_str_eq(result, "{\"01\"} '0'");
   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb),
                    "force /m(0) \"11\"\n"
                    "force /m(1) \"01\", \"11\" at 2002 ns, "
                    "cancel at 1000002 ns\n"
                    "force /m(2)(1) '0', '1' at 10 ns, '0' at 11 ns, "
                    "repeat 5 ns\n");

   // A force of the element cancels the list of a part of it
   tb_rewind(tb);
   fail_unless(shell_eval(sh, "force /m(2) \"11\"", &result));
   fail_unless(shell_eval(sh, "force /m(3) \"11\" {1 ns}", &result));
   fail_unless(shell_eval(sh, "noforce /m(0) /m(3)", &result));
   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb),
                    "force /m(1) \"01\", \"11\" at 2002 ns, "
                    "cancel at 1000002 ns\n"
                    "force /m(2) \"11\"\n");

   // Nothing changes after an error
   tb_rewind(tb);
   fail_if(shell_eval(sh, "force /m(1) \"10\" 0 \"01\"", &result));
   fail_if(shell_eval(sh, "noforce /m(3)", &result));
   fail_unless(shell_eval(sh, "run", &result));
   fail_unless(shell_eval(sh, "examine /m(1) /m(2)", &result));
   ck_assert_str_eq(result, "{\"00\"} {\"11\"}");
   fail_unless(shell_eval(sh, "force", &result));
   ck_assert_str_eq(tb_get(tb), "force /m(2) \"11\"\n");

   tb_free(tb);
   shell_free(sh);
   model_free(m);
   jit_free(j);

   check_expected_errors();
}
END_TEST

static void echo_stdout_handler(const char *buf, size_t nchars, void *ctx)
{
   int *state = ctx;
   ck_assert_str_eq(buf, "hello 3\n");
   ck_assert_int_eq(nchars, 8);
   (*state)++;
}

START_TEST(test_echo)
{
   tcl_shell_t *sh = shell_new(NULL, NULL, NULL);

   int state = 0;
   shell_handler_t handler = {
      .stdout_write = echo_stdout_handler,
      .context = &state,
   };
   shell_set_handler(sh, &handler);

   const char *result = NULL;
   fail_unless(shell_eval(sh, "echo hello [expr 1 + 2]", &result));
   ck_assert_str_eq(result, "");

   ck_assert_int_eq(state, 1);

   shell_free(sh);
}
END_TEST

START_TEST(test_describe1)
{
   const error_t expect[] = {
      { LINE_INVALID, "cannot find name '/not/here'" },
      { -1, NULL }
   };
   expect_errors(expect);

   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();
   jit_t *j = jit_new(ur, mc);

   input_from_file(TESTDIR "/shell/describe1.vhd");

   tree_t arch = parse_check_and_simplify(T_ENTITY, T_ARCH);

   rt_model_t *m = model_new(j, NULL);

   object_t *tops[1] = { tree_to_object(arch) };
   tree_t top = elab(tops, 1, j, ur, mc, NULL, NULL, m);
   fail_if(top == NULL);

   tcl_shell_t *sh = shell_new(top, j, m);
   shell_reset(sh);

   const char *result = NULL;

   const char *tests[][2] = {
      { "/x", "name x path /x kind signal type INTEGER" },
      { "/", "name describe1 path / kind region" },
      { "/b1/", "name b1 path /b1/ kind region" },
      { "/b1/y", "name y path /b1/y kind signal type BIT" },
      { "/not/here", "cannot find name '/not/here'" },
   };

   for (int i = 0; i < ARRAY_LEN(tests); i++) {
      char script[128];
      checked_sprintf(script, ARRAY_LEN(script), "describe %s", tests[i][0]);

      shell_eval(sh, script, &result);
      ck_assert_msg(strcmp(result, tests[i][1]) == 0,
                    "'%s' ==> '%s' (expected '%s')", script, result,
                    tests[i][1]);
   }

   shell_free(sh);
   model_free(m);
   jit_free(j);

   check_expected_errors();
}
END_TEST

START_TEST(test_objects1)
{
   const error_t expect[] = {
      { LINE_INVALID, "cannot find name '/b1/p1/w'" },
      { LINE_INVALID, "'/b1/p1/v' has no field 'c'" },
      { LINE_INVALID, "'/b1/g' is not a signal" },
      { LINE_INVALID, "syntax error, enter help find for usage" },
      { -1, NULL }
   };
   expect_errors(expect);

   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();
   jit_t *j = jit_new(ur, mc);

   input_from_file(TESTDIR "/shell/objects1.vhd");

   tree_t arch = parse_check_and_simplify(T_ENTITY, T_ARCH);

   rt_model_t *m = model_new(j, NULL);

   object_t *tops[1] = { tree_to_object(arch) };
   tree_t top = elab(tops, 1, j, ur, mc, NULL, NULL, m);
   fail_if(top == NULL);

   tcl_shell_t *sh = shell_new(top, j, m);
   shell_reset(sh);

   const char *result = NULL;

   const struct {
      const char *script;
      const char *result;
      bool        error;
   } tests[] = {
      { "find objects /", "/x /c" },
      { "find objects /b1", "/b1/y /b1/g /b1/p1/v" },
      { "find objects -value -r /",
        "/x 5 /c 42 /b1/y {\"101\"} /b1/g {\"hello\"} "
        "/b1/p1/v {(a => 1, b => 2)}" },
      { "find objects -json -kind generic /b1",
        "{\"v\":1,\"objects\":[{\"name\":\"g\",\"path\":\"/b1/g\","
        "\"kind\":\"generic\",\"type\":\"STRING\",\"ranges\":[\"1 to 5\"]}]}" },
      { "run 1 ns", "" },
      { "examine -all -kind variable /b1", "{(a => 2, b => 2)}" },
      { "examine /b1/p1/v.a", "2" },
      { "examine /b1/p1/w", "cannot find name '/b1/p1/w'", true },
      { "examine /b1/p1/v.c", "'/b1/p1/v' has no field 'c'", true },
      { "force /b1/g 1", "'/b1/g' is not a signal", true },
      { "find objects -kind foo /",
        "syntax error, enter help find for usage", true },
   };

   for (int i = 0; i < ARRAY_LEN(tests); i++) {
      const bool ok = shell_eval(sh, tests[i].script, &result);
      ck_assert_int_eq(ok, !tests[i].error);
      ck_assert_msg(strcmp(result, tests[i].result) == 0,
                    "'%s' ==> '%s' (expected '%s')", tests[i].script, result,
                    tests[i].result);
   }

   shell_free(sh);
   model_free(m);
   jit_free(j);

   check_expected_errors();
}
END_TEST

START_TEST(test_when1)
{
   const error_t expect[] = {
      { LINE_INVALID, "cannot find name '/w'" },
      { LINE_INVALID, "only allowed in the script of a condition" },
      { LINE_INVALID, "no condition '7'" },
      { -1, NULL }
   };
   expect_errors(expect);

   mir_context_t *mc = get_mir();
   unit_registry_t *ur = get_registry();
   jit_t *j = jit_new(ur, mc);

   input_from_file(TESTDIR "/shell/when1.vhd");

   tree_t arch = parse_check_and_simplify(T_ENTITY, T_ARCH);

   rt_model_t *m = model_new(j, NULL);

   object_t *tops[1] = { tree_to_object(arch) };
   tree_t top = elab(tops, 1, j, ur, mc, NULL, NULL, m);
   fail_if(top == NULL);

   tcl_shell_t *sh = shell_new(top, j, m);
   shell_reset(sh);

   const char *result = NULL;

   const struct {
      const char *script;
      const char *result;
      bool        error;
   } tests[] = {
      { "when {/n = 6} {incr count; lappend log $now [examine /n]}", "1" },
      { "when -label v {/p1/v > 3 and /clk'event} stop", "2" },
      { "run 12 ns", "" },
      { "set log", "10000000 6" },
      { "run 100 ns", "breakpoint 2 at 15000000 fs when /p1/v > 3 and "
        "/clk'event" },
      { "nowhen v", "" },
      { "when -json", "{\"v\":1,\"whens\":[{\"id\":1,\"condition\":\"/n = 6\","
        "\"script\":\"incr count; lappend log $now [examine /n]\","
        "\"hits\":1}]}" },
      { "breakpoint delete all", "" },
      { "run 20 ns", "" },
      { "set count", "1" },
      { "when {/w = 1}", "cannot find name '/w'", true },
      { "stop", "only allowed in the script of a condition", true },
      { "nowhen 7", "no condition '7'", true },
      { "when", "" },
   };

   for (int i = 0; i < ARRAY_LEN(tests); i++) {
      const bool ok = shell_eval(sh, tests[i].script, &result);
      ck_assert_int_eq(ok, !tests[i].error);
      ck_assert_msg(strcmp(result, tests[i].result) == 0,
                    "'%s' ==> '%s' (expected '%s')", tests[i].script, result,
                    tests[i].result);
   }

   shell_free(sh);
   model_free(m);
   jit_free(j);

   check_expected_errors();
}
END_TEST

Suite *get_shell_tests(void)
{
   Suite *s = suite_create("shell");

   TCase *tc = nvc_unit_test();
   tcase_add_test(tc, test_sanity);
   tcase_add_test(tc, test_examine1);
   tcase_add_test(tc, test_redirect);
   tcase_add_test(tc, test_force1);
   tcase_add_test(tc, test_force2);
   tcase_add_test(tc, test_force3);
   tcase_add_exit_test(tc, test_exit, 5);
   tcase_add_test(tc, test_echo);
   tcase_add_test(tc, test_describe1);
   tcase_add_test(tc, test_objects1);
   tcase_add_test(tc, test_when1);
   suite_add_tcase(s, tc);

   return s;
}
