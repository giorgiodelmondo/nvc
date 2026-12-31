// The variable of a loop is shared by several combinational procedures
module comb20;
   reg [7:0]  a = 0;
   reg [15:0] b = 0;
   reg [3:0]  na;
   reg [4:0]  nb;
   integer    i;

   always @* begin
      na = 0;
      for (i = 0; i < 8; i = i + 1) na = na + a[i];
   end

   always @* begin
      nb = 0;
      for (i = 0; i < 16; i = i + 1) nb = nb + b[i];
   end

   initial begin
      #1 a = 8'h17; b = 16'hf00f;
      #1 if (na !== 4 || nb !== 8) $display("FAILED 2 %d %d", na, nb);
      b = 16'hffff;
      #1 if (na !== 4 || nb !== 16) $display("FAILED 3 %d %d", na, nb);
      else $display("PASSED");
   end
endmodule
