// Decimal value of one bit signed vectors
module signed13;
  reg signed        x;
  reg               y;
  reg [8*8-1:0]     s;
  integer           errors;

  task check(input integer line, input [63:0] got, input [63:0] want);
    if (got !== want) begin
      $display("line %0d: got '%s' but expected '%s'", line, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;
    x = 1;
    y = 1;

    $swrite(s, "%0d", x);
    check(`__LINE__, s, "-1");
    $swrite(s, "%0d", $signed(y));
    check(`__LINE__, s, "-1");
    $swrite(s, "%0d", 1'sb1);
    check(`__LINE__, s, "-1");
    $swrite(s, "%0d", y);
    check(`__LINE__, s, "1");
    $swrite(s, "%b", x);
    check(`__LINE__, s, "1");
    x = 0;
    $swrite(s, "%0d", x);
    check(`__LINE__, s, "0");

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
