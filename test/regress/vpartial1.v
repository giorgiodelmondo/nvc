// Writes to variables in blocks and subroutines that are partly outside
// the bounds of the variable
module vpartial1;
  integer errors;

  task check(input integer line, input integer i, input [99:0] got,
             input [99:0] want);
    if (got !== want) begin
      $display("line %0d: %0d: got %b but expected %b", line, i, got, want);
      errors = errors + 1;
    end
  endtask

  task test(input integer lo);
    reg [7:0]  a, wa;
    reg [99:0] b, wb;
    reg [0:7]  c, wc;
    reg [3:0]  d, wd;
    reg [4:0]  v;
    integer    i;
    begin
      v = 5'b1x0z1;

      a = 8'h55;
      wa = 8'h55;
      a[lo +: 5] = v;
      for (i = 0; i < 5; i = i + 1)
        if (lo + i >= 0 && lo + i < 8) wa[lo + i] = v[i];
      check(`__LINE__, lo, a, wa);

      a[lo] = 1'b0;
      if (lo >= 0 && lo < 8) wa[lo] = 1'b0;
      check(`__LINE__, lo, a, wa);

      b = {25{4'h5}};
      wb = b;
      b[lo * 13 -: 70] = {14{v}};
      for (i = 0; i < 70; i = i + 1)
        if (lo * 13 - i >= 0 && lo * 13 - i < 100)
          wb[lo * 13 - i] = v[4 - i % 5];
      check(`__LINE__, lo, b, wb);

      c = 8'h55;
      wc = 8'h55;
      c[lo +: 5] = v;
      for (i = 0; i < 5; i = i + 1)
        if (lo + i >= 0 && lo + i < 8) wc[lo + i] = v[4 - i];
      check(`__LINE__, lo, c, wc);

      // Parts of a concatenation
      d = 4'b0101;
      wd = d;
      a = 8'h55;
      wa = 8'h55;
      {d[lo +: 2], a[lo -: 3]} = v;
      for (i = 0; i < 2; i = i + 1)
        if (lo + i >= 0 && lo + i < 4) wd[lo + i] = v[3 + i];
      for (i = 0; i < 3; i = i + 1)
        if (lo - i >= 0 && lo - i < 8) wa[lo - i] = v[2 - i];
      check(`__LINE__, lo, d, wd);
      check(`__LINE__, lo, a, wa);
    end
  endtask

  integer n;
  initial begin
    errors = 0;
    for (n = -10; n <= 15; n = n + 1)
      test(n);
    n = 32'bx;
    begin : block
      reg [7:0] a;
      a = 8'h55;
      a[n +: 4] = 0;
      check(`__LINE__, n, a, 8'h55);
    end

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
