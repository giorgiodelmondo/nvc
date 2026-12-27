// Condition after "iff" in an event control: 1800-2017 section 9.4.2.3
module reg1 (input logic clk, rst_n, en, d, output logic q);
  always_ff @(posedge clk iff en or negedge rst_n)
    if (!rst_n) q <= 0;
    else q <= d;
endmodule

module iff1;
  logic       clk = 0, en = 0, rst_n = 1, d = 1, q, a = 0, b = 0;
  logic [3:0] v = 0;
  int         n = 0, m = 0, idx = 0;
  event       e, ea [3];
  real        r = 0;
  string      s = "a";

  always #5 clk = ~clk;

  reg1 u (.*);

  function automatic logic f(string s, logic x);
    $display("condition %s at %0d", s, $time);
    return x;
  endfunction

  always @(posedge clk iff en) n <= n + 1;
  always @(posedge clk iff n > 1, negedge clk iff !en) m++;

  // The condition does not start the process by itself
  always @(v iff v[0]) $display("v=%h at %0d", v, $time);
  always @(v[2:1] iff a) $display("v[2:1]=%b at %0d", v[2:1], $time);

  // With an expression
  always @(v + 4'd1 iff a) $display("v + 1 at %0d", $time);
  always @(posedge (a ^ b) iff v > 2) $display("a ^ b at %0d", $time);

  // Named events
  always @(e iff v == 3) $display("e at %0d", $time);
  always @(ea[idx] iff a) $display("ea[%0d] at %0d", idx, $time);
  always @(ea[1] iff a, r iff r > 1.5, s iff s != "b")
    $display("list r=%.1f s=%s at %0d", r, s, $time);

  // Evaluated only when the event happens
  always @(posedge a iff f("one", 0), posedge a iff f("two", 1),
           posedge b iff f("three", 1))
    $display("function at %0d", $time);

  always @((posedge a iff b) or (negedge a iff b))
    $display("nested at %0d", $time);

  initial begin
    #12 en = 1;
    #20 $display("n=%0d m=%0d q=%b", n, m, q);
    rst_n = 0;
    #1 $display("q=%b", q);
    rst_n = 1;
    en = 0;
    #20 $display("n=%0d m=%0d q=%b", n, m, q);
    v = 1;
    #1 v = 2;
    #1 v = 3;
    #1 a = 1;
    #1 b = 1;
    #1 v = 4;
    #1 v = 7;
    #1 v = 0;
    #1 v = 3;
    a = 0;
    #1 ->e;
    ->ea[0];
    ->ea[1];
    #1 a = 1;
    #1 ->ea[0];
    ->ea[1];
    #1 idx = 1;
    #1 ->ea[1];
    r = 1;
    #1 r = 2;
    s = "b";
    #1 s = "c";
    #1 b = 1'bx;
    #1 a = 0;
    #1;
    fork
      begin
        @(posedge clk iff en);
        $display("enabled at %0d", $time);
      end
      #13 en = 1;
    join
    repeat (2) @(negedge clk iff n > 3);
    $display("n=%0d at %0d", n, $time);
    $finish;
  end
endmodule
