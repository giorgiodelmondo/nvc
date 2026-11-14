module descloc3_mod(input clk, output reg q);
  wire w;
  assign w = clk;

  always @(posedge clk)
    q <= ~q;
endmodule
