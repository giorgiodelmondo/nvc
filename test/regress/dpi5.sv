module dpi5;
  import "DPI-C" function int dpi1_add(int a, int b);
  import "DPI-C" function int dpi5_missing(int a);
  import "DPI-C" dpi5_other = function void other();
  import "DPI-C" function void dpi5_unused();    // Not an error

  function int f(int x);
    return dpi5_missing(x);
  endfunction

  initial begin
    #1;
    $display("not reached %0d", f(dpi1_add(1, 1)));
    other();
  end
endmodule
