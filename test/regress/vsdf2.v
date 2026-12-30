`timescale 1ps/1ps
// Limits of timing checks from an SDF file
module vsdf2_cell (input d, clk, rst, set, input [1:0] v);
  reg n_su = 0, n_ho = 0, n_rc = 0, n_rm = 0, n_rc2 = 0, n_rm2 = 0, n_v = 0;
  reg n_wh = 0, n_wl = 0, n_pr = 0, n_sk = 0;
  specify
    $setup(d, posedge clk, 1, n_su);
    $hold(posedge clk, d, 1, n_ho);
    $recovery(posedge rst, posedge clk, 1, n_rc);
    $removal(posedge rst, posedge clk, 1, n_rm);
    $recovery(negedge set, posedge clk, 1, n_rc2);
    $removal(negedge set, posedge clk, 1, n_rm2);
    $setup(v[0], posedge clk, 1, n_v);
    $width(posedge clk, 1, 0, n_wh);
    $width(negedge clk, 1, 0, n_wl);
    $period(posedge clk, 1, n_pr);
    $skew(posedge clk, negedge rst, 1000, n_sk);
  endspecify
endmodule

module vsdf2;
  reg d = 0, clk = 0, rst = 0, set = 1;
  reg [1:0] v = 0;
  vsdf2_cell u (d, clk, rst, set, v);

  initial begin
    // Everything changes 10 before the first edge, and 10 after the second
    #100 d = 1; rst = 1; set = 0; v = 1;
    #10 clk = 1;
    #100 clk = 0;
    #5 $display("before %b%b%b%b", u.n_su, u.n_rc, u.n_rc2, u.n_v);
    rst = 0; set = 1;
    #100 clk = 1;
    #10 d = 0; rst = 1; set = 0;
    #5 $display("after %b%b%b", u.n_ho, u.n_rm, u.n_rm2);
    #80 clk = 0;
    #100 $display("clock %b%b%b%b", u.n_wh, u.n_wl, u.n_pr, u.n_sk);
    $finish;
  end
endmodule
