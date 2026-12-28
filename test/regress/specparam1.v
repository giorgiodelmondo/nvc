// Specparams in delays, timing checks and outside specify blocks,
// IEEE 1800-2023 section 6.20.5
`timescale 1ns/1ps
module specparam1_cell (input d, c, output reg q, output [3:0] w);
  parameter P = 1;
  specparam tr = 1.5, ti = 2, tm = 1:2:3, tp = P * 2;

  assign #tr w[0] = d;
  assign #ti w[1] = d;
  assign #(tm) w[2] = d;
  assign #(tr + tp) w[3] = d;

  always @(posedge c) q <= #ti d;

  specify
    specparam ts = 2, th = 1.25, PATHPULSE$ = 1;
    $setup(d, posedge c, ts);
    $hold(posedge c, d, th);
    $width(posedge c, tr);
  endspecify
endmodule

module specparam1;
  reg d = 0, c = 0;
  wire q;
  wire [3:0] w;
  integer errors = 0;

  specparam1_cell #(.P(3)) u (d, c, q, w);

  task check(input [4:0] value);
    if ({q, w} !== value) begin
      $display("FAILED at %t: %b, expected %b", $realtime, {q, w}, value);
      errors = errors + 1;
    end
  endtask

  initial begin
    #10 d = 1;
    #1.4 check(5'bx0000);
    #0.2 check(5'bx0001);     // 11.6
    #0.5 check(5'bx0111);     // 12.1
    #2.9 c = 1;               // 15
    #1.9 check(5'bx0111);     // 16.9
    #0.2 check(5'b10111);     // 17.1
    #0.3 check(5'b10111);     // 17.4
    #0.2 check(5'b11111);     // 17.6
    if (errors == 0)
      $display("PASSED");
  end
endmodule
