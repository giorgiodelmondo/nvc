// Instances added to other modules with bind, see 1800-2023 section 23.11
package bind1_pack;
  typedef enum logic [1:0] {IDLE, RUN, HALT} state_t;
  localparam BASE = 40;
  function automatic int twice(int x);
    return 2 * x;
  endfunction
endpackage

import bind1_pack::*;
typedef logic [2:0] small_t;

`define CONN(p, s) .p(s)

interface bus_if (input logic clk);
  logic [7:0] data;
  modport mon (input data, input clk);
endinterface

module leaf (input logic [7:0] d);
  wire [7:0] w = d + 1;
endmodule

module dut import bind1_pack::*; #(parameter W = 8)
           (input logic clk, bus_if b, input logic [W-1:0] a);
  typedef struct packed { logic [3:0] hi, lo; } pair_t;
  pair_t  p;
  state_t st;
  wire    par;
  localparam L = W / 2;

  function automatic logic [W-1:0] inv(input logic [W-1:0] v);
    return ~v;
  endfunction

  leaf u_leaf (.d(8'(a)));

  initial begin
    p  = 8'h5a;
    st = RUN;
    b.data = 8'(a) + 1;
  end
endmodule

// Compares a value of the scope it is instantiated in
module chk #(parameter W = 1, ID = 0, parameter type T = logic [W-1:0])
           (input T a, input T e);
  initial begin
    #1;
    bind1.count[ID]++;
    if (a !== e || $bits(T) != W) begin
      $display("FAILED %m %h %h", a, e);
      bind1.failed = 1;
    end
  end
endmodule

module mon (bus_if.mon m, input state_t s, output logic q);
  assign q = ^m.data;
  always @(posedge m.clk) begin
    bind1.count[9]++;
    if (s != RUN)
      bind1.failed = 1;
  end
endmodule

module holder;
  // The target is elaborated before this instance
  bind dut chk #(.W(8), .ID(6)) h (.a(8'(a)), .e(b.data - 8'd1));
endmodule

module bind1;
  logic clk = 0, failed = 0;
  int   count [10];

  bus_if b1 (clk), b2 (clk), b3 (clk), b4 (clk);

  dut #(8) u1 (.clk, .b(b1), .a(8'h12));
  dut #(4) u2 (.clk, .b(b2), .a(4'h3));

  if (1) begin : g
    dut #(8) u (.clk, .b(b3), .a(8'h0));
  end

  for (genvar i = 1; i < 2; i++) begin : f
    dut #(8) u (.clk, .b(b4), .a(8'(i)));
  end

  holder h1 ();

  // All instances, a list, one instance and one in a generate block
  bind dut chk #(.W(W), .ID(0)) c0 (.a(a), .e(~inv(a)));
  bind dut : u1, g.u chk #(4, 1) c1 (p.lo, 4'ha);
  bind u2 chk #(.W(L), .ID(2)) c2 (.a(a[L-1:0]), .e(2'b11));
  bind f[1].u chk #(.W(8), .ID(3)) c3 (.e(8'h02), .a(u_leaf.w));

  initial begin
    #2 clk = 1;
    #1;
    if (count[0] != 4 || count[1] != 2 || count[2] != 1 || count[3] != 1
        || count[4] != 1 || count[5] != 4 || count[6] != 4 || count[7] != 8
        || count[8] != 0 || count[9] != 4)
      $display("FAILED count %p", count);
    else if (u1.par !== ^8'h13 || u2.par !== ^8'h04)
      $display("FAILED %b %b", u1.par, u2.par);
    else if (!failed)
      $display("PASSED");
  end
endmodule

bind bind1.u1 chk #(8, 4) c4 (.a(p), .e(8'h5a));
bind dut chk #(.W(3), .ID(5), .T(small_t)) c5 (`CONN(a, 3'(st)),
                                               `CONN(e, 3'd1));
bind dut chk #(.W(32), .ID(7)) c7 [1:0] (.a(twice(BASE)), .e(80));
bind dut mon m1 (.m(b), .s(st), .q(par));
bind holder leaf unused (.d(8'h00));
