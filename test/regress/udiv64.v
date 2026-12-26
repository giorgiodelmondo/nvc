// Unsigned 64-bit division when the operands have the top bit set
module udiv64;
  reg [63:0] a, b;
  reg [62:0] c;
  integer    errors;

  task check(input integer n, input [63:0] got, input [63:0] expect);
    if (got !== expect) begin
      errors = errors + 1;
      $display("FAIL %0d: got %h expected %h", n, got, expect);
    end
  endtask

  initial begin
    errors = 0;
    a = 64'hffffffffffffffff;
    b = 64'h8000000000000000;
    c = 63'h7fffffffffffffff;
    check(1, a / 2, 64'h7fffffffffffffff);
    check(2, a % 16, 64'd15);
    check(3, a / b, 64'd1);
    check(4, a % b, 64'h7fffffffffffffff);
    check(5, b / a, 64'd0);
    check(6, b % a, b);
    check(7, a / a, 64'd1);
    check(8, c / 7, 64'h1249249249249249);
    check(9, a / 0, 64'bx);
    check(10, $signed(a) / 2, 64'd0);
    check(11, a / {63'b0, 1'bx}, 64'bx);
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
