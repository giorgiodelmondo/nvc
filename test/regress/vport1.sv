module vport1_sub #(parameter W = 4) (
    input  logic         clk,
    input  logic [W-1:0] a,
    input  wire  [W-1:0] b = W + 1,
    input  logic [W-1:0] c = 7,
    output wire  [W-1:0] y,
    output logic [W-1:0] q );
  assign y = a + b + c;
  always @(posedge clk) q <= y;
endmodule

module vport1;
  parameter W = 4;

  reg        clk = 0;
  reg  [3:0] a = 1;
  wire [3:0] b = 2;
  wire [3:0] y, q, y2, q2, y3, q3, y4, q4, y5, q5;

  // Name only, defaults for c
  vport1_sub u1 (.clk, .a, .b, .y, .q);

  // Both ports with the default value
  vport1_sub u2 (.clk(clk), .a(a), .y(y2), .q(q2));

  // Explicitly unconnected ports do not use the default
  vport1_sub u3 (.clk, .a, .b(), .c(4'd0), .y(y3), .q(q3));

  // Connected ports ignore the default
  vport1_sub u4 (.clk, .a, .b(a), .c(a), .y(y4), .q(q4));

  // Implicit connections, also through a generate block
  generate
    if (1) begin : g
      wire [3:0] y, q, c;
      assign c = 3;
      assign y5 = y;
      assign q5 = q;
      vport1_sub u5 (.*);
      vport1_sub u6 (.*, .c(4'd9), .y(), .q());
    end
  endgenerate

  task check(input integer id, input [3:0] value, input [3:0] want);
    if (value !== want) begin
      $display("FAILED %0d: %b != %b", id, value, want);
      $finish;
    end
  endtask

  initial begin
    #1;
    check(1, y, 10);
    check(2, y2, 13);
    check(3, y3, 4'bxxxx);
    check(4, y4, 3);
    check(5, y5, 6);
    clk = 1;
    #1;
    check(6, q, 10);
    check(7, q2, 13);
    check(8, q4, 3);
    check(9, q5, 6);
    a = 2;
    #1;
    check(10, y, 11);
    check(11, y5, 7);
    $display("PASSED");
    $finish;
  end
endmodule
