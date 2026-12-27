// Input ports are nets unless declared with "var"
package vport3_pack;
  typedef struct packed {logic a; logic [2:0] b;} s_t;
  typedef enum logic [1:0] {A, B, C} e_t;
  typedef struct {logic [3:0] a; logic b;} u_t;
  typedef logic [3:0] arr_t [2];
endpackage

module opens import vport3_pack::*;
  (input logic a, input logic [3:0] b, input reg c, input s_t s, input e_t e,
   input integer i, input time t, input u_t u, input arr_t x,
   input logic y [2], inout logic io, input wire w,
   input int n, input bit k, input var logic v, input var [1:0] z,
   input var logic [1:0] vx [2]);
  initial begin
    #1;
    $display("nets %b %b %b %b %b %b %b", a, b, c, s, e, io, w);
    $display("%b %b %b %b %b %b", i, t, u.a, u.b, x[1], y[0]);
    $display("variables %0d %b %b %b %b", n, k, v, z, vx[1]);
  end
endmodule

module nonansi (a, b, c, q);
  input logic a;
  input var logic [1:0] b;
  input reg c;
  output var logic [1:0] q;
  initial #2 $display("%b %b %b %b", a, b, c, q);
endmodule

module ptype #(parameter type T = logic [3:0]) (input T d, input var T v);
  initial #3 $display("%b %b", d, v);
endmodule

// Processes sensitive to an input which is connected to a constant
module consts (input logic [3:0] a, input reg [3:0] b, input wire [3:0] c,
               output logic [3:0] x, y, z);
  always @* x = a + 4'd1;
  always @* y = b + 4'd1;
  always @* z = c + 4'd1;
endmodule

module child (input logic [7:0] d, input var logic [7:0] v,
              output var logic [7:0] q);
  always_comb q = d ^ v;
endmodule

module vport3;
  logic [3:0] init = 4'd5, x1, y1, z1, x2, y2, z2;
  logic [7:0] d, q;

  opens u1 ();
  nonansi u2 ();
  ptype u3 ();
  ptype #(int) u4 ();
  ptype #(vport3_pack::s_t) u5 ();
  consts u6 (4'd3, 4'd4, 4'd5, x1, y1, z1);
  consts u7 (init, init + 4'd1, init, x2, y2, z2);
  child u8 (.d, .v(d), .q);

  initial begin
    d = 8'h55;
    #4 $display("%0d %0d %0d %0d %0d %0d", x1, y1, z1, x2, y2, z2);
    $display("%h", q);
    force u8.d = 8'haa;
    #1 $display("%h", q);
    release u8.d;      // The net has the value of its driver again
    #1 $display("%h %h", u8.d, q);
    $finish;
  end
endmodule
