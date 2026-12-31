// A subroutine declared later in the module hides one from a wildcard import
package pack;
  function int f(int x);
    return 100 + x;
  endfunction
  function int g(int x);
    return 200 + x;
  endfunction
  task h(output int x);
    x = 300;
  endtask
endpackage

module latesubr1;
  import pack::*;
  int a, b, c, d;

  initial begin
    begin : inner
      import pack::*;   // The names of this scope are used
      d = f(1);
    end
    a = f(1);
    b = g(1);
    h(c);
    if (a == 2 && b == 201 && c == 3 && d == 101)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d %0d", a, b, c, d);
  end

  function int f(int x);
    return x + 1;
  endfunction

  task h(output int x);
    x = 3;
  endtask
endmodule
