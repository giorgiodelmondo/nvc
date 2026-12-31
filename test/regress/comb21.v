// The parentheses of an implicit event list can be on different lines
module comb21;
  reg       a = 0, b = 0;
  reg [3:0] q;

  always @( *
    // Comment
    ) q[0] = a & b;

  always @(*
    ) q[1] = a | b;

  always @( /* Comment */ * ) q[2] = a ^ b;

  always @(
    *) q[3] = ~a;

  initial begin
    #1 a = 1;
    #1;
    if (q !== 4'b0110) begin $display("FAILED %b", q); $finish(1); end
    b = 1;
    #1;
    if (q !== 4'b0011) begin $display("FAILED %b", q); $finish(1); end
    $display("PASSED");
  end
endmodule
