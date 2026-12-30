// Processes, delays and events
`timescale 1ns/1ps
module syntax3; int errors = 0; task chk(int n, logic ok); if (ok !== 1) begin errors++; $display("FAILED %0d at %0t", n, $time); end endtask
  reg clk = 0; reg [7:0] a, b, c, d; event e1, e2; integer n, m, k, l, x1, x2, x3; reg r1; wire w1; wire [7:0] wd; reg [3:0] cnt; real rl;
  always #5 clk = ~clk;
  assign #3 w1 = r1; assign #(2, 4) wd = a;
  task tst(input integer t, output integer r); begin #t r = t + n; end endtask
  task automatic tau(input integer t, output integer r); begin integer loc; loc = t; #t r = loc; end endtask
  task tdis; begin #2 x1 = 1; #20 x1 = 2; end endtask
  task tret(input int v); if (v > 3) return; x2 = v; endtask
  initial begin n = 0; r1 = 0; a = 0; b = 0; x1 = 0; #1;
    // intra assignment delays
    a = 1; b = #4 a; chk(1, $realtime == 5.0 && b == 1); a = 2; c <= #3 a; a = 7; #2 chk(2, c !== 2); #2 chk(3, c === 2);
    d = @(posedge clk) a; chk(4, $time == 15 && d == 7); b = repeat (2) @(posedge clk) a + 1; chk(5, $time == 35 && b == 8);
    c <= repeat (2) @(posedge clk) 8'h55; a = 0; @(posedge clk); #1 chk(6, c == 2); @(posedge clk); #1 chk(7, c == 8'h55);
    // inertial delay of a continuous assignment
    #4 r1 = 1; #2 r1 = 0; #5 chk(8, w1 === 0); r1 = 1; #3 #0 chk(9, w1 === 1); a = 8'hff; #1 chk(10, wd === 0); #1 #0 chk(11, wd === 8'hff); a = 0; #3 chk(12, wd === 8'hff); #1 #0 chk(13, wd === 0);
    // events
    fork begin @(e1 or e2) n = 1; end begin @(e1, e2) m = 2; end #2 -> e2; join chk(14, n == 1 && m == 2);
    fork begin @e1; k = 1; @e1 k = 2; end begin #1 -> e1; #1 -> e1; end join chk(15, k == 2);
    // static task called twice, automatic task called twice
    n = 0; fork tst(5, x2); #1 tst(9, x3); join chk(16, x2 == 9 || x2 == 5); chk(17, x3 == 9); fork tau(5, x2); #1 tau(9, x3); join chk(18, x2 == 5 && x3 == 9);
    // disable of a task from outside and named blocks
    fork tdis; #5 disable tdis; join chk(19, x1 == 1); tret(2); tret(9); chk(20, x2 == 2);
    begin : outer for (n = 0; n < 10; n = n + 1) begin : inner if (n == 3) disable inner; if (n == 6) disable outer; k = n; end end chk(21, n == 6 && k == 5);
    // wait
    cnt = 0; fork begin wait (cnt == 3) l = $time; end repeat (5) #1 cnt = cnt + 1; join chk(22, l == $time - 2); wait (cnt == 5) chk(23, 1);
    // blocking and nonblocking order
    a = 1; b = 2; a <= b; b <= a; #0 chk(24, a == 1 && b == 2); #1 chk(25, a == 2 && b == 1); a = 3; a <= 4; a <= 5; #1 chk(26, a == 5);
    c <= #5 1; c <= #2 2; #3 chk(27, c == 2); #3 chk(28, c == 1);
    // force and release
    force wd = 8'h12; #5 chk(29, wd === 8'h12); release wd; #1 chk(30, wd === a || wd === 5); force b = a + 1; a = 9; #1 chk(31, b == 10); release b; #1 chk(32, b == 10); b = 1; chk(33, b == 1); assign b = 4; b = 5; chk(34, b == 4); deassign b; b = 6; chk(35, b == 6);
    // loops with event control
    n = 0; repeat (3) @(negedge clk) n = n + 1; chk(36, n == 3); n = 0; while (n < 4) begin @(clk); n = n + 1; end chk(37, n == 4); for (n = 0; n < 3; n = n + 1) #1; chk(38, n == 3);
    fork : jn forever begin #1 m = m + 1; end #4; join_any disable jn; m = 0; #5 chk(39, m == 0);
    fork begin : bb #3 k = 77; end join_none k = 5; #1 chk(40, k == 5); wait fork; chk(41, k == 77);
    begin fork automatic int q = 4; begin #(q) x1 = q; end join end chk(42, x1 == 4); for (int i = 0; i < 3; i++) fork automatic int j = i; #(j + 1) x3 = j; join_none; #2 chk(43, x3 == 0 || x3 == 1); wait fork; chk(44, x3 == 2);
    rl = 1.6; n = $time; #rl chk(45, $realtime - n > 1.59 && $realtime - n < 1.61); #(rl * 2) ; #1.4ns ; n = 0; @(posedge clk iff n == 0) ; chk(46, clk == 1);
    if (errors == 0) $display("PASSED"); $finish; end
endmodule
