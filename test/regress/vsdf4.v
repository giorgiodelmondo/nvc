// Selection of min:typ:max delays and errors in an SDF file
`timescale 1ns/1ps
module vsdf4_buf (input a, output y);
  buf (y, a);
  specify
    (a => y) = (1:2:3, 4:5:6);
  endspecify
endmodule

module vsdf4;
  parameter P = 10:20:30;
  localparam L = P + (1:2:3);
  wire [(4:5:6):0] w;
  reg a = 0;
  wire y1, y2, y3;
  vsdf4_buf u1 (a, y1);
  vsdf4_buf u2 (a, y2);
  vsdf4_buf u3 (a, y3);

  always @(y1) $display("y1 %b %0t", y1, $time);
  always @(y2) $display("y2 %b %0t", y2, $time);
  always @(y3) $display("y3 %b %0t", y3, $time);

  initial begin
`ifdef CALL
    $sdf_annotate("vsdf4.sdf");
`endif
    #100 a = 1;
    #(1:2:3) $display("delay %0t", $time);
    #100 $display("P %0d %0d %0d", P, L, $bits(w));
    $finish;
  end
endmodule
