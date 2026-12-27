// Event controls inside an assignment
`timescale 1ns/1ns
module intra3;
  logic clk = 0; int d = 0, q = 0, n = 2, p = 0, idx = 0; int arr[4];
  always #5 clk = ~clk;
  always @(d) q <= @(posedge clk) d;
  always @(d) p <= repeat (n) @(posedge clk) d;
  always @(d) arr[idx] <= @(negedge clk) d;
  always @(q) $display("q=%0d at %0t", q, $time);
  always @(p) $display("p=%0d at %0t", p, $time);
  initial begin #1 d = 1; #1 d = 2; idx = 1; #1 d = 3; n = 1; idx = 2; #10 d = 4; #30 $display("%0d %0d %0d %0d", arr[0], arr[1], arr[2], arr[3]); $finish; end
endmodule
