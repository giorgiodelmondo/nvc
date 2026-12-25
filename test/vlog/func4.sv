module func4;
  int a, b;
  wire w;
  function void v(int x);
    if (x > 1)
      return x;                 // Error
  endfunction
  function int f(int x, output int y);
    y = x;
    return x;
  endfunction
  function int g(int x, int z);
    return;                     // Error
  endfunction
  task t(input int x);
  endtask
  assign w = f(1, a);           // Error
  initial begin
    a = v(1);                   // Error
    a = f(1, 2);                // Error
    a = f(1, w);                // Error
    a = g(.x(1), 2);            // Error
    a = g(.x(1), .y(2));        // Error
    a = g(1, .x(2));            // Error
    a = g(.x(1));               // Error
    g(1, 2);                    // Warning
    a = t(1);                   // Error
    $display(.x(1));            // Error
  end
  function void k(int x);
    t(x);                       // Error
  endfunction
endmodule
