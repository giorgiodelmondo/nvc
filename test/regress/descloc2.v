module descloc2_sub(input clk, input [3:0] d, output reg [3:0] q);
  wire n;
  assign n = d[0];

  always @(posedge clk)
    q <= d;
endmodule

module descloc2;
  reg        clk = 1'b0;
  wire [3:0] d, q;
  integer    k;

  descloc2_sub u (.clk(~clk), .d(d), .q(q));

  generate
    if (1) begin : g
      wire w;
      assign w = clk;
    end
  endgenerate
endmodule
