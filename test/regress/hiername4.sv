// Member of a structure in another instance connected to a port
package pk; typedef struct packed { logic v; logic [7:0] a; } req_t; endpackage
interface sif (input clk, input rst); pk::req_t tl; logic w; int n = 0; assign w = tl.v; endinterface
module ssram(input clk, input pk::req_t t);
  sif u_if(.clk(clk), .rst(1'b0));
  assign u_if.tl = t;
endmodule
module mon(input clk, input [7:0] addr, input v); always @(posedge clk) $display("%h %b", addr, v); endmodule
module dut(input clk);
  pk::req_t r = '0; always @(negedge clk) begin r.a <= r.a + 1; r.v <= ~r.v; end
  ssram u_s(.clk(clk), .t(r));
endmodule
module hiername4; bit clk; always #5 clk = ~clk;
  dut u_dut(.clk(clk));
  mon m(.clk(u_dut.u_s.u_if.clk), .addr(u_dut.u_s.u_if.tl.a), .v(u_dut.u_s.u_if.w));
  initial #40 $finish;
endmodule
