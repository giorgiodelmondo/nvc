// Array parameters of reals, strings, and structures
`timescale 1ns/1ns
package tp; typedef logic [7:0] tab_t [4]; typedef struct packed {logic [3:0] a, b;} ps_t; typedef struct {int x; logic [3:0] y;} us_t;
 function automatic tab_t mk(int k); for (int i = 0; i < 4; i++) mk[i] = 8'(i * k); endfunction localparam tab_t PT = mk(7); parameter int PI [0:2] = '{3{4}}; endpackage
module rom #(parameter logic [7:0] D [4] = '{8'd1, 8'd2, 8'd3, 8'd4}, parameter int N = 2, parameter int M [1:0][2:0] = '{default: 9}) (input logic [1:0] a, output logic [7:0] q);
  assign q = D[a]; localparam int S = D[1] + D[3]; logic [S-1:0] v; localparam logic [7:0] E [4] = D; int k = 1;
  initial #1 $display("%m %0d %0d %0d %0d q=%0d S=%0d %0d %0d N=%0d M=%0d %0d %0d E=%0d %0d", D[0], D[1], D[2], D[3], q, S, $bits(v), $size(D), N, M[1][2], M[0][0], M[k][1], E[k], E[3]);
  if (D[0] == 1) initial #2 $display("%m one"); endmodule
module coef #(parameter real C [3] = '{1.0, 2.0, 3.0}, parameter string S [2] = '{"a", "b"}, parameter int P [2] = '{1, 2}, parameter tp::us_t U [2] = '{'{1, 2}, '{3, 4}}, parameter tp::ps_t PS = '{1, 2}) (); real x; int i = 1;
  initial #3 $display("%m %f %f %s %s %0d %0d U=%0d %0d PS=%h", C[0], C[1], S[0], S[i], P[0], P[1], U[1].x, U[i].y, PS); endmodule
module param3;
  import tp::*;
  coef c0(); coef #('{0.5, 1.5, 2.5}, '{"xx", "yy"}, '{8, 9}, '{'{5, 6}, '{7, 8}}, '{3, 4}) c1();
endmodule
