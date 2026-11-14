// $setuphold and $recrem are checked as $setup and $hold, and $recovery and
// $removal; edges select the events and limits are in the units of the
// timescale
`timescale 1ns/1ps
module vsetuphold1_ff (input d, input ck, input rst);
  reg notifier;
  specify
    $setuphold (posedge ck, d, 1.5, 0.5, notifier);
    $recrem (negedge rst, posedge ck, 1, 1);
  endspecify
endmodule

module vsetuphold1;
  reg d = 0, ck = 0, rst = 1;

  vsetuphold1_ff u (.d(d), .ck(ck), .rst(rst));

  initial begin
    #10 d = 1;
    #1 ck = 1;        // Setup violation at 11 ns
    #1 ck = 0;        // Not a reference event
    #0.2 d = 0;       // No hold violation: last reference at 11 ns
    #4.8 ck = 1;      // 17 ns
    #0.2 d = 1;       // Hold violation at 17.2 ns
    #2.8 rst = 0;     // 20 ns
    #0.5 ck = 0;
    #0.3 ck = 1;      // Recovery violation at 20.8 ns
    #10 $finish;
  end
endmodule
