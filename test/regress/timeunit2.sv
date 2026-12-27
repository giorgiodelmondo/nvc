timeunit 10ns; timeprecision 1ns;
module timeunit2; logic clk = 0; always #1 clk = ~clk; real h = 0.5; realtime x; initial begin #1.26 $display("%f", $realtime); #h $display("%f", $realtime); x = 25ns; $display("%f", x); #(x) $display("%f", $realtime); $finish; end
  wire (weak0, weak1) #2 w = clk; wire a; assign (strong0, strong1) w = $realtime > 2 ? 1'b0 : 1'bz; always @(w) $display("w=%b %f", w, $realtime);
endmodule
