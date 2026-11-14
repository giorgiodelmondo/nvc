// SDF annotation of the timing check limits of a Verilog instance
`timescale 1ns/1ps
module vsdf1_dff (input D, input CK, output reg Q);
  reg notifier;
  always @(posedge CK) Q <= D;
  specify
    $setuphold (posedge CK, D, 0.1, 0.05, notifier);
  endspecify
endmodule

module vsdf1_net (input d, input ck, output q1, output q2);
  vsdf1_dff r1 (.D(d), .CK(ck), .Q(q1));
  vsdf1_dff r2 (.D(d), .CK(ck), .Q(q2));
endmodule

module vsdf1;
  reg d = 0, ck = 0;
  wire q1, q2;

  vsdf1_net dut (.d(d), .ck(ck), .q1(q1), .q2(q2));

  initial begin
    #10 d = 1;
    #1 ck = 1;       // 1 ns after the data
    #1 ck = 0;
    #3 d = 0;
    #5 ck = 1;
    #0.5 d = 1;      // 0.5 ns after the reference
    #5 $finish;
  end
endmodule
