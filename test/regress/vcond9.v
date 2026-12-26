// Conditions wider than one bit
module vcond9;
  reg [7:0]     n;
  reg [99:0]    w;
  reg [2:0]     r;
  integer       errors, i;

  task check(input integer line, input [2:0] got, input [2:0] want);
    if (got !== want) begin
      $display("line %0d: got %b but expected %b", line, got, want);
      errors = errors + 1;
    end
  endtask

  // Each bit is one if a condition was true
  task test;
    begin
      r = 0;
      if (n)
        r[0] = 1;
      while (n && !r[1])
        r[1] = 1;
      r[2] = n ? 1 : 0;
    end
  endtask

  task testw;
    begin : block
      r = 0;
      if (w)
        r[0] = 1;
      while (w) begin
        r[1] = 1;
        w = w & 0;
        r[2] = 1;
        for (i = 0; w; i = i + 1)
          r[2] = 0;
      end
    end
  endtask

  initial begin
    errors = 0;

    n = 8'b10000000;
    test;
    check(`__LINE__, r, 3'b111);
    n = 8'b0x001000;
    test;
    check(`__LINE__, r, 3'b111);
    n = 8'bz0000001;
    test;
    check(`__LINE__, r, 3'b111);
    n = 0;
    test;
    check(`__LINE__, r, 3'b000);
    n = 8'b0x00z000;
    test;
    check(`__LINE__, r, 3'bx00);

    w = 0;
    testw;
    check(`__LINE__, r, 3'b000);
    w[80] = 1;
    testw;
    check(`__LINE__, r, 3'b111);
    w = 1;
    testw;
    check(`__LINE__, r, 3'b111);
    w = 100'bz;
    testw;
    check(`__LINE__, r, 3'b000);
    w[80] = 1;
    testw;
    check(`__LINE__, r, 3'b111);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
