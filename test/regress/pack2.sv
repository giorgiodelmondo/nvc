// The result of reading a signal is the first operand of an operation
// which is not generated inline
module pack2;
   reg         clk = 0;
   reg [2:0]   left = 7, step = 2;
   reg [67:0]  wide = 1;
   reg [2:0]   sum = 0, neg = 0;
   reg [31:0]  a = 100, q = 0, m = 0;
   integer     fails = 0, n = 0;
   reg [2:0]   ref_left = 7;

   function automatic [2:0] sub(input [2:0] x, input [2:0] y);
      sub = x - y;
   endfunction

   always @(posedge clk) begin : p
      reg [2:0] v;
      v = left - step;
      left <= v;
      neg <= -left;
      sum <= sub(left, 3'd1);
      q <= a / 7;
      m <= a % 7;
      a <= a + 1;
      wide <= wide + left;
   end

   // The value is only extended to a width which needs an array
   reg [32:0]   half = 33'h1_2345_6789;
   reg [65:0]   ext;
   reg signed [32:0] shalf = -5;
   reg signed [79:0] sext;
   reg [65:0]   rep;

   always @(posedge clk) ext <= half;
   always @(posedge clk) sext <= shalf;
   always @(posedge clk) rep <= half * 66'd3;

   reg [67:0] ref_wide = 1;
   initial begin
      repeat (2000) begin
         #1 clk = 1;
         #1 clk = 0;
         if (sum !== ((ref_left - 1) & 7) || neg !== ((8 - ref_left) & 7)
             || q !== (100 + n) / 7 || m !== (100 + n) % 7)
            fails = fails + 1;
         ref_wide = ref_wide + ref_left;
         ref_left = ref_left - 2;
         n = n + 1;
         if (ext !== 66'h1_2345_6789 || sext !== -80'sd5
             || rep !== 66'h3_69d0_369b)
            fails = fails + 1;
         if (left !== ref_left || wide !== ref_wide) fails = fails + 1;
      end
      if (fails == 0) $display("PASSED");
      else $display("FAILED %0d", fails);
   end
endmodule
