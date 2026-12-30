`timescale 1ns/1ps
module leaf #(parameter real PR = 1.5, parameter P = 8'h1f,
              parameter string PS = "hi", localparam LP = P + 1)
  (input a, output reg [3:0] y, inout w);
  always @(posedge a) y <= y + 1;
endmodule

module b;
  reg a = 0;
  wire [3:0] y;
  wire w;
  wand wa;
  wor wo;
  tri0 t0;
  tri1 t1;
  triand ta;
  trior to;
  supply0 s0;
  supply1 s1;
  tri t;
  uwire uw;
  trireg tr;
  real r = 1.25;
  shortreal sr = 0.5;
  integer i = -3;
  time tm = 5;
  byte by = "A";
  string s = "text";
  int q[$];
  int d[];
  int as[string];
  typedef enum {RED, GREEN} col_t;
  col_t col = GREEN;
  struct packed {bit [3:0] h; logic l;} ps;
  struct {int m; real n;} us;
  reg [7:0] mem [0:3];
  reg [7:0] m2 [1:0][2:0];
  event ev;
  bit [69:0] wide = 5;
  reg signed [7:0] sg = -5;
  int ia[4] = '{1,2,3,4};
  real ra[2] = '{0.5, 1.5};
  assign uw = a;
  leaf u(a, y, w);
  initial begin : blk
    automatic int loc = 4;
    q = '{1,2,3};
    d = new[2];
    as["x"] = 5;
    ps = '1;
    us.m = 3;
    us.n = 2.5;
    forever #5 a = ~a;
  end
endmodule
