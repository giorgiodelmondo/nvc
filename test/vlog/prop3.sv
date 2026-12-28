module prop3(input logic clk, a, output logic y);
  default clocking @(posedge clk); endclocking
  assert property ($past(a) |-> $stable(a));                // OK
  always @(posedge clk) y <= $past(a);                      // Error
  initial assert ($rose(a));                                // Error
  always_comb if ($stable(a, @(posedge clk)));              // Error
  initial $strobe($sampled(a));                             // Error
endmodule
