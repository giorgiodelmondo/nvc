// Changes at time zero are seen by timing checks
`timescale 1ps/1ps
module tcheck1_sub (input clk, d, input [1:0] v);
  reg n_fall = 0, n_rise = 0;
  specify
    $setup(negedge d, posedge clk, 20, n_fall);
    $setup(posedge d, posedge clk, 20, n_rise);
    $setup(v[3], posedge clk, 20, n_rise);      // Not a bit of the port
  endspecify
endmodule

module tcheck1;
  reg clk, d;
  tcheck1_sub u (clk, d, 2'b0);
  initial begin
    clk = 0;
    d = 0;
    #10 clk = 1;
    #1;
    if (u.n_fall === 0 || u.n_rise !== 0)
      $display("FAILED %b %b", u.n_fall, u.n_rise);
    else
      $display("PASSED");
    $finish;
  end
endmodule
