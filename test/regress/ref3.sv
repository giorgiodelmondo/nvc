// References to local variables and from functions in packages
`timescale 1ns/1ns
package q; function automatic void add1(ref int x); x++; endfunction
function automatic int g(input int n); int t; t = n; add1(t); add1(t); return t; endfunction endpackage
module ref3; import q::*; localparam int K = g(4); logic [K-1:0] v; int a[2] = '{1, 2}; int hits = 0; real r1 = 2.5; string s1 = "b"; logic en = 0; int mon;
 function automatic void bump(ref int x[2]); foreach (x[i]) add1(x[i]); endfunction
 task automatic both(ref int x, ref int y); repeat (2) @(x or y) hits++; endtask
 task automatic rs(ref real rr, ref string ss); rr += 1.0; ss = {ss, "!"}; #1; rr += 1.0; endtask
 task automatic pulse(ref logic e, input int n); repeat (n) begin e = 1; #2 e = 0; #2; end endtask
 task automatic poll(const ref int x, output int o); while (x < 10) #1; o = x; endtask
 always @(posedge en) $display("en %0t", $time);
 initial begin automatic int l[2] = '{5, 6}; automatic int k = 1; automatic real lr = 0.5; automatic string ls = "z"; automatic logic le = 0;
  $display("%0d %0d", K, $bits(v)); bump(a); bump(l); $display("%0d %0d %0d %0d", a[0], a[1], l[0], l[1]);
  fork both(a[0], a[k]); begin #1 a[1] = 9; #1 a[0] = 9; end join $display("hits %0d", hits);
  rs(r1, s1); rs(lr, ls); $display("%0.1f %s %0.1f %s", r1, s1, lr, ls); pulse(en, 2); pulse(le, 1);
  fork poll(a[k], mon); begin #3 a[1] = 12; end join $display("%0d %0t", mon, $time); $display("%0d", g(4)); $finish; end
endmodule
