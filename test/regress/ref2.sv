// Events and waits on arguments passed by reference
`timescale 1ns/1ns
interface ifc; int q[2]; logic v = 0; task automatic go(ref int x); x = x + 100; endtask endinterface
module ref2; ifc i0(); int q; int arr[8]; event ev; logic [3:0] x4[4]; logic s = 0; typedef int row_t[3]; row_t mm[2];
  task automatic edges(ref logic c, output int n); n = 0; repeat (3) begin @(posedge c or negedge c); n++; end endtask
  task automatic el(ref int v[8], input int k); @(v[k]); $display("v[%0d]=%0d at %0t", k, v[k], $time); endtask
  task automatic lvl(ref logic c); wait (c == 1); $display("wait %0t", $time); endtask
  task automatic row(ref row_t r); r[1] = r[0] + 1; r[2] = 9; endtask
  task automatic nib(ref logic [3:0] n); n[2:1] = 2'b11; n[0] = 1'bz; endtask
  task automatic two(ref int a, const ref int b, input int c, output int d, inout int e); a = b + c; d = a + b; e = e + d; endtask
  task automatic forkin(ref int a); fork automatic int c = a; begin #2 $display("c=%0d", c); end join_none endtask
  function automatic int fr(ref int a, input int b = 4); a += b; return a; endfunction
  int n, y;
  initial begin automatic int k = 0, d1, e1 = 1;
    fork edges(s, n); begin #1 s = 1; #1 s = 0; #1 s = 1; end join $display("n=%0d", n); s = 0;
    fork el(arr, 5); begin #1 arr[4] = 1; #1 arr[5] = 42; end join
    fork lvl(s); #3 s = 1; join
    mm[1][0] = 4; row(mm[1]); $display("%0d %0d %0d", mm[1][0], mm[1][1], mm[1][2]); k = 1; mm[1][0] = 7; row(mm[k]); $display("%0d", mm[1][1]); k = 5; row(mm[k]); $display("%0d", mm[0][1]);
    x4[2] = 0; nib(x4[2]); $display("%b", x4[2]); two(arr[0], arr[5], 3, d1, e1); $display("%0d %0d %0d", arr[0], d1, e1); two(k, k, 3, d1, d1); $display("%0d %0d", k, d1);
    forkin(arr[0]); #3; i0.go(q); i0.go(i0.q[1]); $display("%0d %0d", q, i0.q[1]); y = fr(q) + fr(q, 1); $display("%0d %0d", y, q); void'(fr(arr[k])); $display("%0d", arr[k & 7]);
    $finish; end
endmodule
