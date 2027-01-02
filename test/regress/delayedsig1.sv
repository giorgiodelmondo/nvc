// Delayed signals of timing checks with negative limits
module delayedsub1(input clk, rst, d, output reg q);
  wire dclk, drst, dd;
  reg n;
  time tclk = 0, trst = 0, td = 0;
  always @(dclk) tclk = $time;
  always @(drst) trst = $time;
  always @(dd) td = $time;
  always @(posedge dclk) q <= dd;
  specify
    $recrem(posedge clk, negedge rst, 40, -10, n,,, dclk, drst);
    $setuphold(posedge clk, d, -20, 30, n,,, dclk, dd);
  endspecify
endmodule

module delayedsub2(input clk, d);
  wire dclk, dd;
  reg n;
  time tclk = 0, td = 0;
  always @(dclk) tclk = $time;
  always @(dd) td = $time;
  specify
    $setuphold(posedge clk, d, 30, -15, n,,, dclk, dd);
  endspecify
endmodule

module delayedsig1;
  reg clk = 0, rst = 1, d = 0;
  wire q;
  delayedsub1 u1(clk, rst, d, q);
  delayedsub2 u2(clk, d);
  initial begin
    #100 clk = 1;
    #15 d = 1;
    #85 rst = 0;
    #100;
    // The clock is delayed by the most negative of both checks, the data
    // of u2 by its negative hold time, and both by one time unit more
    if (u1.tclk == 121 && u1.trst == 200 && u1.td == 115 && q === 1
        && u2.tclk == 100 && u2.td == 131)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d %b %0d %0d", u1.tclk, u1.trst, u1.td, q,
               u2.tclk, u2.td);
  end
endmodule
