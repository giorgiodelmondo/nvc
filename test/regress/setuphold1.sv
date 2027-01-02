// Delayed reference and data nets of $setuphold and $recrem
`timescale 1ps/1ps
module m(input c, input [1:0] d, input r); reg n; wire dc; wire [1:0] dd; wire dr, dr2;
 specparam th = -62;
 specify $setuphold(posedge c, d[0], 116, th, n,,, dc, dd[0]); $setuphold(posedge c, d[1], 116, -10, n,,, dc, dd[1]); $recrem(negedge r, posedge c, 0, 0, n,,, dr, ); endspecify
endmodule
module setuphold1; reg c=0, r=1; reg [1:0] d=0; m u(c,d,r);
 initial begin #200 $display("%b %b %b (0 00 1)", u.dc, u.dd, u.dr); d=3; r=0; c=1; #5 $display("%b %b %b (1 00 0)", u.dc, u.dd, u.dr); #10 $display("%b (10)", u.dd); #50 $display("%b (11)", u.dd); end
endmodule
