module tclforce2_sub(input clk, input [3:0] d, output reg [3:0] q);
  initial q = 0;
  always @(posedge clk) q <= d;
endmodule

module tclforce2;
  reg clk;
  reg [3:0] v;
  wire [3:0] w = v;
  wire net;
  wire [3:0] q;
  real r;
  integer rises, falls, changes;

  assign net = clk;

  tclforce2_sub u(net, w, q);

  initial begin
    clk = 0;
    v = 5;
    r = 0.5;
    rises = 0;
    falls = 0;
    changes = 0;
  end

  always @(posedge clk) rises = rises + 1;
  always @(negedge clk) falls = falls + 1;
  always @(w) changes = changes + 1;

  always @(posedge clk)
    if (rises == 40) begin
      $display("finish at %0t", $time);
      $finish;
    end
endmodule
