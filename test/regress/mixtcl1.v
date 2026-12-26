// Modules instantiated from VHDL by mixtcl1.vhd
module cell2 (input a, output reg b);
   reg t = 1'b0;
   always @(a) begin
      t = a;
      b = ~t;
   end
endmodule

module filt #(parameter W = 8, parameter DEPTH = 4)
   (input clk, input [W-1:0] din, output reg [W-1:0] dout);
   localparam TOP = W - 1;
   reg [W-1:0]  d1 = 0, D1 = 0;
   reg [W-1:0]  mem [0:3];
   wire [1:0]   inv;
   integer      count = 0;
   always @(posedge clk) begin : main
      integer n;
      n = count + 1;
      count = n;
      d1 <= din;
      D1 <= d1;
      mem[1] <= din;
      dout <= d1;
   end
   genvar i;
   generate
      for (i = 0; i < 2; i = i + 1) begin : g
         wire x = d1[i];
         cell2 c (.a(x), .b(inv[i]));
      end
   endgenerate
endmodule

// An instance and a signal with the name of the module
module same (input clk);
   reg only = 1'b1, both = 1'b0;
   leaf same (.clk(clk));
endmodule

module leaf (input clk);
   reg both = 1'b1;
   reg [3:0] deep = 4'd5;
endmodule

module twin (input clk);
   reg [2:0] twin = 3'd6;
endmodule

// Names that only differ in case and an escaped identifier
module spell (input din);
   reg DIN = 1'b1, \a+b = 1'b0;
endmodule
