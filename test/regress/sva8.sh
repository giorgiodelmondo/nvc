set -xe

# Reasons why a concurrent assertion is not checked and errors for the
# sampled value functions

cat >sva8_pack.sv <<'EOT'
package sva8_pack;
  sequence one; 1'b1 ##1 1'b0; endsequence
  property two; one; endproperty
  localparam X = 1;
  property three; X == 1; endproperty
endpackage
EOT

skip () {
  # skip REASON BODY: the only assertion in the module is not checked
  cat >test.sv <<EOT
module sub(input logic clk); logic v = 0; string s; endmodule
module top;
  import sva8_pack::*;
  logic clk = 0, a = 0, b = 0;
  string s = "x";
  real r = 0;
  int q[\$], cnt = 0;
  sub u(clk);
  function int outer(input int x); return x + cnt; endfunction
  task wait_task(); #1 a = 0; endtask
  $2
  initial repeat (4) #1 clk = ~clk;
endmodule
EOT
  nvc -a sva8_pack.sv test.sv 2>err
  grep "sorry, 1 concurrent assertion in this file is not checked: $1" err
  nvc -e top -r
}

skip "throughout is not supported" \
     "assert property (@(posedge clk) a throughout b);"
skip "repetition with \[= or \[-> is not supported" \
     "assert property (@(posedge clk) a [->1] ##1 b);"
skip "the property does not have a clock" "assert property (a);"
skip "more than one clock is not supported" \
     "assert property (@(posedge clk) a |=> @(negedge clk) a);"
skip "a clock with more than one event is not supported" \
     "assert property (@(posedge clk or posedge a) b);"
skip "no visible declaration for c" "assert property (@(posedge clk) c);"
skip "assertions in procedures are not supported" \
     "always @(posedge clk) assert property (a);"
skip "cover sequence is not supported" \
     "cover sequence (@(posedge clk) a);"
skip "local variables are not supported in p" \
     "property p; int x; (a, x = 1) |=> x == 2; endproperty
      assert property (@(posedge clk) p);"
skip "property or sequence p is too large or recursive" \
     "property p; a |=> p; endproperty assert property (@(posedge clk) p);"
skip "wrong arguments for p" \
     "property p(x); x; endproperty assert property (@(posedge clk) p(a, b));"
skip "argument y of p is missing" \
     "property p(x, y); x |-> y; endproperty
      assert property (@(posedge clk) p(a));"
skip "a variable of this type cannot be used" \
     "assert property (@(posedge clk) s == \"y\");"
skip "a variable of this type cannot be used" \
     "assert property (@(posedge clk) r > 1.0);"
skip "an expression of this kind cannot be used" \
     "assert property (@(posedge clk) cnt++ < 0);"
skip "a function which uses more than its arguments cannot be used" \
     "assert property (@(posedge clk) outer(1) > 5);"
skip "this system function cannot be used" \
     "assert property (@(posedge clk) \$random == 0);"
skip "the action block may wait" \
     "assert property (@(posedge clk) a) else #1 cnt++;"
skip "the action block may wait" \
     "assert property (@(posedge clk) a) else wait_task();"
skip "disable iff is not supported here" \
     "property p; disable iff (b) a; endproperty
      assert property (@(posedge clk) a |-> p);"
skip "\$time is not supported in a disable condition" \
     "assert property (@(posedge clk) disable iff (\$time > 0) a);"
skip "bounds of a delay or repetition must be constant" \
     "assert property (@(posedge clk) 1 |-> ##[1:cnt] a);"
skip "name X in the declaration of three is not visible" \
     "logic X; assert property (@(posedge clk) three);"
skip "a property cannot be used as a sequence" \
     "assert property (@(posedge clk) (a |-> b) ##1 a);"
skip "sampled value function '\$past_gclk' is not supported" \
     "assert property (@(posedge clk) \$past_gclk(a));"

# Found when the design is elaborated
late () {
  cat >test.sv <<EOT
module sub(input logic clk); string s = "x"; endmodule
module top;
  parameter N = -1;
  logic clk = 0, a = 0;
  sub u(clk);
  $2
  initial repeat (4) #1 clk = ~clk;
endmodule
EOT
  nvc -a test.sv -e top -r 2>err
  grep "$1" err
}

late "bounds of a delay or repetition are not valid" \
     "assert property (@(posedge clk) 1 |-> ##N a);"
late "this name cannot be used in an expression with sampled values" \
     "assert property (@(posedge clk) u.s == \"y\");"
late "does not need a tick of the clock" \
     "assert property (@(posedge clk) a [*0]);"

# Errors
fail () {
  cat >test.sv <<EOT
module top;
  logic clk, a, b;
  $2
endmodule
EOT
  ! nvc -a test.sv 2>err
  grep "$1" err
}

fail "can only be used in a concurrent assertion or in a procedure" \
     "assign b = \$past(a);"
fail "can only be used in a concurrent assertion or in a procedure" \
     "function logic f; f = \$rose(a); endfunction"
fail "a procedure with one clock that does not wait" \
     "always @(posedge clk or a) b <= \$past(a);"
fail "a procedure with one clock that does not wait" \
     "always @(posedge clk) begin #1 b <= \$past(a); end"
fail "must be the clock of the procedure" \
     "always @(posedge clk) b <= \$past(a, 1, , @(negedge clk));"
fail "number of clock ticks must be at least one" \
     "always @(posedge clk) b <= \$past(a, 0);"
fail "number of clock ticks must be constant" \
     "always @(posedge clk) b <= \$past(a, clk);"
fail "a variable declared in a procedure cannot be used" \
     "always @(posedge clk) for (int i = 0; i < 2; i++) b <= \$past(i);"
fail "'\$past_gclk' is not supported" \
     "always @(posedge clk) b <= \$past_gclk(a);"
