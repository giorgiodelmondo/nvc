// Time scale of this and other modules
`timescale 10ns/10ps
module a; initial if (0) $display; wire x; endmodule
module b; reg y; endmodule
`timescale 1us/1ns
module printtimescale1;
  a u(); b v();
  generate if (1) begin : gg a w(); initial #2 $printtimescale; end endgenerate
  initial begin $printtimescale; $printtimescale(printtimescale1.u); $printtimescale(v); $printtimescale(gg.w); $printtimescale(zz); #3 $finish; end
endmodule
