`timescale 1ns/1ns
module intra4_sub(input logic c); int g = 0; int m [0:1][0:1]; event e; always @(e) $display("e %0t", $time); endmodule
module intra4; logic clk = 0; always #5 clk = ~clk; logic nd = 1'bx; int k = 0; logic [7:0] x, y;
 intra4_sub s(clk); real xr;
 initial begin #60 $finish; end
 initial begin automatic int loc = 4; s.g = #1 3; $display("%0d %0t", s.g, $time); s.g <= @(posedge clk) loc; loc = 9; #6 $display("%0d %0t", s.g, $time);
  ->> @(negedge clk) s.e; ->> repeat (2) @(negedge clk) s.e; ->> #1 s.e; #1ns; s.m[1][k] = @(posedge clk) 8; $display("%0d %0t", s.m[1][0], $time);
  x = 8'ha5; {y[3:0], y[7:4]} <= @(posedge clk) x; x = 0; #11 $display("%h", y); #nd $display("nd %0t", $time);
  x[3:0] <= repeat (k) @(clk) 7; #1 $display("%h %0t", x, $time); end
endmodule
