// Arguments passed by reference: 1800-2023 section 13.5.2
`timescale 1ns/1ns
package pk;
  task automatic bump(ref int x, input int by); x += by; #1 x += by; endtask
  function automatic int twice(const ref int x); return 2 * x; endfunction
endpackage
module sub; int g = 5; logic [3:0] v = 1; task automatic add(ref int x); x += g; endtask endmodule
module ref1;
  import pk::*;
  typedef struct {int a; logic [7:0] b;} us_t; typedef struct packed {logic [3:0] h, l;} ps_t; typedef enum {A, B, C} e_t;
  int a = 1, i = 2, arr[4] = '{10,20,30,40}, m[2][2] = '{'{1,2},'{3,4}}; logic clk = 0, d = 0; us_t u = '{7, 8'h55}; ps_t p = 8'h12; e_t e = A; real r = 1.5; string s = "ab"; logic [7:0] w = 8'hf0; logic [99:0] wide = 3; int cnt = 0;
  sub s0();
  always #5 clk = ~clk;
  task automatic inc(ref int x); x = x + 1; endtask
  task automatic swap(ref int x, ref int y); int tmp; tmp = x; x = y; y = tmp; endtask
  task automatic wait_clk(ref logic c, input int n); repeat (n) @(posedge c); endtask
  task automatic drive(ref logic q, ref logic c); q = 1; @(negedge c); q = 0; #1; endtask
  task automatic watch(ref int x, output int seen); @(x) seen = x; endtask
  function automatic void setst(ref us_t z); z.a = z.a + 1; z.b[3:0] = 4'hc; endfunction
  function automatic int sum(const ref int v[4]); sum = 0; for (int k = 0; k < 4; k++) sum += v[k]; endfunction
  function automatic void fillm(ref int v[2][2], input int x); foreach (v[i, j]) v[i][j] = x + i * 2 + j; endfunction
  task automatic misc(ref ps_t pp, ref e_t ee, ref real rr, ref string ss, ref logic [7:0] ww, ref logic [99:0] wi);
    pp.h = pp.l; ee = C; rr = rr * 2; ss = {ss, "c"}; ww[3:0] = ww[7:4]; ww[7] = 0; wi = wi << 80; wi[0] = 1; endtask
  task automatic nest(ref int x); inc(x); inc(x); x++; bump(x, 10); endtask
  task automatic par(ref int x, ref int y); fork begin #1 x = 100; end begin #2 y = x + 1; end join endtask
  function automatic int rec(ref int x, input int n); if (n == 0) return x; x++; return rec(x, n - 1); endfunction
  always @(a) cnt++;
  int seen, loc_out;
  initial begin automatic int l = 5; automatic int la[3] = '{1,2,3}; automatic us_t lu = '{1, 2}; automatic string ls = "x"; #1;
    inc(a); $display("%0d", a); inc(l); $display("%0d", l); inc(arr[1]); inc(arr[i]); $display("%0d %0d", arr[1], arr[2]); inc(arr[i + 5]); inc(la[1]); inc(la[i]); inc(la[i + 9]); $display("%0d %0d %0d", la[0], la[1], la[2]);
    swap(a, l); $display("%0d %0d", a, l); swap(arr[0], arr[3]); swap(a, a); $display("%0d %0d %0d", arr[0], arr[3], a); inc(m[1][0]); $display("%0d", m[1][0]); inc(u.a); inc(lu.a); $display("%0d %0d", u.a, lu.a);
    wait_clk(clk, 2); $display("t=%0t", $time); fork drive(d, clk); begin #1 $display("d=%b %0t", d, $time); #5 $display("d=%b %0t", d, $time); end join
    fork watch(a, seen); #3 a = 77; join $display("%0d", seen); setst(u); setst(lu); $display("%0d %h %0d %h", u.a, u.b, lu.a, lu.b);
    $display("%0d %0d", sum(arr), sum(arr)); 
    fillm(m, 9); $display("%0d %0d %0d %0d", m[0][0], m[0][1], m[1][0], m[1][1]); misc(p, e, r, s, w, wide); $display("%h %0d %f %s %h %h", p, e, r, s, w, wide);
    nest(a); nest(l); nest(arr[0]); $display("%0d %0d %0d %0d", a, l, arr[0], 0); par(a, l); $display("%0d %0d", a, l); $display("%0d %0d", rec(a, 3), rec(l, 4)); $display("%0d %0d %0d", twice(a), twice(l), twice(arr[2]));
    s0.add(a); inc(s0.g); s0.add(l); $display("%0d %0d %0d", a, s0.g, l); #1 $display("cnt %0d", cnt); $finish; end
endmodule
