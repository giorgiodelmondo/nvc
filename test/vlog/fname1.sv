package fname1_p;
  function automatic int pf(); return 5; endfunction
endpackage

module fname1;
  function automatic int f(input int n = 0);
    if (n == 0) f = 1;                // OK
    else begin : b
      f = f(n - 1);                   // OK
      f[3] = 1;                       // OK
      f += f;                         // OK
    end
  endfunction
  function int g(); return f; endfunction    // Error
  task tk; endtask
  int x;
  wire [31:0] w = f;                  // Error
  initial begin
    x = fname1_p::pf;                 // Error
    f = 3;                            // Error
    x = f[1];                         // Error
    x = tk;                           // Error
    $display("%0d", f + 1);           // Error
    x = f() + f(2) + fname1_p::pf();  // OK
    tk;                               // OK
  end
endmodule
