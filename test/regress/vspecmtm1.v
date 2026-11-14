module dut (input clk, input d, input [3:0] a, output q);
  reg notifier;

  assign q = d;

  specify
    // min:typ:max limits and part selects in terminal descriptors
    $setuphold (posedge clk, negedge d, 0:0:0, 0:0:0);
    $setuphold (posedge clk, posedge d, 0:1:2, 0:0:0, notifier);
    $setup (d, posedge clk, 1:2:3);
    $hold (posedge clk, d, 0:0:0, notifier);
    $width (posedge clk, 0:0:0, 0, notifier);
    $period (posedge clk, 1:2:3);
    $recovery (posedge clk, d, 0:0:0);
    ( a[1:1] *> q ) = (0, 0);
    ( a[3:2] *> q ) = (0, 0);
    ( a[0+:2] *> q ) = (0, 0);
  endspecify
endmodule

module vspecmtm1;
  reg clk = 0, d = 0;
  reg [3:0] a = 0;
  wire q;

  dut u (clk, d, a, q);

  initial begin
    #5 d = 1;
    #5 clk = 1;
    #5 clk = 0;
    #1;
    if (q !== 1'b1) $display("FAILED");
    else $display("PASSED");
    $finish;
  end
endmodule
