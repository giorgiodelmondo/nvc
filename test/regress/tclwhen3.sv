module sub #(parameter W = 8, parameter [3:0] P = 5, parameter real R = 2.5)
   (input clk, output reg [W-1:0] q);
   typedef enum logic [1:0] {IDLE, BUSY, ERR} st_t;
   st_t st = IDLE;
   reg [7:0] mem [0:3];
   reg signed [3:0] diff = 2;
   integer total = 0;

   initial q = 0;

   always @(posedge clk) begin : blk
      int k;
      logic [79:0] wide;
      k = q * 2;
      wide = 0;
      total = total + k;       // 16
      q <= q + 1;
      diff <= diff - 1;
      mem[q[1:0]] = 8'ha0 + q;
      st <= q == 3 ? ERR : BUSY;
   end
endmodule

module tclwhen3;
   reg clk = 0;
   wire [3:0] q;
   sub #(.W(4)) uut(clk, q);
   initial repeat (20) #5 clk = ~clk;
endmodule
