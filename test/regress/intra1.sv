`timescale 1ns/100ps
module intra1;
  int a, b, i; int arr[4]; real r = 1.26; realtime rt = 2.34; int q, s; logic clk = 0; parameter real P = 1.26; parameter Q = 3;
  initial begin b = 1; #1 b = 2; #1 b = 3; #1 b = 4; end
  initial #60 $finish; initial begin i = 0; #1 i = 1; #1 i = 2; #1 i = 3; end
  initial begin #0.5; a = #1.0 b; $display("a=%0d", a); arr[i] = #1 b * 10 + i; $display("%0d %0d", arr[1], arr[2]); end
  initial begin #10; #1.26 $display("%f", $realtime); #r $display("%f", $realtime); #(r * 2) $display("%f", $realtime); #rt $display("%f", $realtime);
    #P $display("%f", $realtime); #(P + 0.01) $display("%f", $realtime); #Q $display("%f", $realtime); #1260ps $display("%f", $realtime); #(P/2) $display("%f", $realtime);
    b = #1.26 5; $display("%f", $realtime); s <= #1.26 3; @(s) $display("%f", $realtime); end
  wire #1.26 w = clk; initial #40 clk = 1; always @(w) $display("w %f", $realtime);
  initial #300 $finish;
endmodule
