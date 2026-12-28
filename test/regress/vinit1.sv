// Functions called from the initial values of variables
module vinit1;
  int a = 2;
  function int bump();
    a = a + 1;
    return a;
  endfunction
  int c = bump();
  int d = bump();

  initial begin
    if (a !== 4 || c !== 3 || d !== 4) $fatal(1, "%0d %0d %0d", a, c, d);
    #1;
    if (a !== 4) $fatal(1, "%0d", a);
    $display("PASSED");
  end
endmodule
