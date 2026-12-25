// The width of an element of an unpacked array in expressions
module elemwidth1;
  reg [7:0]  m[0:3];
  reg [7:0]  n[0:1][0:3];
  reg        b[0:3];
  integer    errors;

  task check(input integer num, input [31:0] got, input [31:0] expect);
    if (got !== expect) begin
      errors = errors + 1;
      $display("FAIL %0d: got %h expected %h", num, got, expect);
    end
  endtask

  initial begin
    errors = 0;
    m[1] = 8'h7f;
    n[1][2] = 8'hc5;
    b[2] = 1'b1;
    check(1, {1'b1 ? m[1] : 1'b0}, 32'h7f);
    check(2, {1'b0 ? 1'b0 : n[1][2]}, 32'hc5);
    check(3, {4'h1, 1'b1 ? m[1] : 1'b0}, 32'h17f);
    check(4, {m[1] + 1'b1}, 32'h80);
    check(5, {1'b1 ? b[2] : 1'b0, 3'b0}, 32'h8);
    check(6, {1'b1 ? m[1][6:4] : 1'b0, 1'b0}, 32'he);
    check(7, {1'b1 ? m[1][7] : 1'b1, 1'b1}, 32'h1);
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
