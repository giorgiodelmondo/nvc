module sub #(parameter W = 8, parameter [3:0] P = 5,
             parameter NAME = "none", parameter real R = 2.5)
   (input clk, output reg [W-1:0] q);
   localparam D = W * 2;
   localparam [7:0] MASK = 8'h5x;
   reg [3:0] mem [0:1];
   genvar g;

   generate for (g = 0; g < 2; g = g + 1) begin : gen
      localparam TEN = g * 10;
   end endgenerate

   initial q = 0;

   always @(posedge clk) begin : blk
      integer j;
      int k;
      logic [70:0] wide;
      real x;
      k = q + 1;
      x = k / 2.0;
      wide = 0;
      for (int i = 0; i < 3; i++) j = i;
      for (int i = 0; i < 5; i++) j = j + i;
      mem[q[0]] = q;
      q <= q + 1;
   end
endmodule

module tclobj2;
   reg clk = 0;
   wire [3:0] q;
   sub #(.W(4), .NAME("four")) uut(clk, q);
   initial repeat (20) #5 clk = ~clk;
endmodule
