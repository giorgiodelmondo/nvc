// Name of a function as a variable in its own body and calls in other
// instances
module fname2_sub;
  int n = 0;
  function int f(input int k = 3); f = k; f[4] = 1; f += f; endfunction
  function void vf(); n++; endfunction
  task tk; n += 10; endtask
endmodule

module fname2;
  fname2_sub u();
  function automatic int fact(input int n);
    if (n < 2) fact = 1;
    else begin : b
      fact = fact(n - 1);
      fact *= n;
    end
  endfunction
  function int g(); fname2.u.vf; return u.f() + fname2.u.f(1); endfunction
  int x;
  initial begin
    u.tk;
    u.vf;
    u.vf();
    x = g();
    if (x == 72 && u.n == 13 && fact(5) == 120) $display("PASSED");
    else $display("FAILED %0d %0d %0d", x, u.n, fact(5));
  end
endmodule
