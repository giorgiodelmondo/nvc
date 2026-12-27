// Hierarchical calls of functions and tasks declared in generate blocks
module gencall2;
  parameter int K = 1;
  int total = 0;
  for (genvar i = 0; i < 2; i++) begin : g
    int calls = 0;
    function automatic int f(input int x);
      calls++;
      return x + i;
    endfunction
    task t(input int x);
      #1 total = total + x * (i + 1);
    endtask
    if (i == 1) begin : h
      function int f2(input int x);
        return f(x) * 2;
      endfunction
    end
  end
  if (1) begin : one
    function int neg(input int x);
      return -x;
    endfunction
  end
  initial begin
    if (g[1].f(5) != 6 || g[0].f(5) != 5) $fatal(1, "f");
    if (g[1].h.f2(2) != 6 || g[K].f(1) + one.neg(2) != 0) $fatal(1, "f2");
    g[1].t(3);
    g[0].t(4);
    if (total != 10 || $time != 2) $fatal(1, "t %0d", total);
    if (g[0].calls != 1 || g[1].calls != 3) $fatal(1, "calls");
    $display("PASSED");
  end
endmodule
