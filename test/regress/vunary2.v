// Reduction and logical operators as operands of wider expressions
module vunary2;
  reg [7:0]   a;
  reg [15:0]  r;
  reg [99:0]  w;
  reg [3:0]   sh;
  integer     errors;

  task check(input integer line, input [99:0] got, input [99:0] want);
    if (got !== want) begin
      $display("line %0d: got %h but expected %h", line, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;
    a = 8'h01;
    sh = 3;

    r = (^a) << sh;
    check(`__LINE__, r, 8);
    r = (|a) << 3;
    check(`__LINE__, r, 8);
    r = (!a[1]) << 3;
    check(`__LINE__, r, 8);
    r = (~|a[7:1]) << sh;
    check(`__LINE__, r, 8);
    r = ((^a) << sh) >> sh;
    check(`__LINE__, r, 1);
    r = ((^a) << 1) | (^a);
    check(`__LINE__, r, 3);
    r = (~&a) <<< 4;
    check(`__LINE__, r, 16);
    w = (^a) << 80;
    check(`__LINE__, w, 100'h1_0000_0000_0000_0000_0000);
    w = (a && 1) << 80;
    check(`__LINE__, w, 100'h1_0000_0000_0000_0000_0000);
    if (((^a) << sh) + 16'd0 != 8)
      errors = errors + 1;
    r = ~(|a);
    check(`__LINE__, r, 16'hfffe);
    r = -(|a);
    check(`__LINE__, r, 16'hffff);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
