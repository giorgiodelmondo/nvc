module t; int a, arr[3]; logic [7:0] w; wire int n; logic [31:0] l4; const int k = 3; localparam int P = 2;
  task automatic inc(ref int x); x++; endtask
  task automatic b(ref logic x); endtask
  task automatic c(const ref int x); x = 1; endtask
  function automatic void f(const ref int x); inc2(x); endfunction
  function automatic void inc2(ref int x); x++; endfunction
  task automatic nb(ref int x); x <= 1; fork #1 x = 2; join_none endtask
  initial begin inc(3); inc(a + 1); b(w[2]); inc(n); inc(k); inc(P); inc({a}); c(a); inc(arr[1]); end
endmodule
