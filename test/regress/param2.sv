// Module parameters that are unpacked arrays: 1800-2023 section 6.20.2
`timescale 1ns/1ns
package tp; typedef logic [7:0] tab_t [4]; typedef struct packed {logic [3:0] a, b;} ps_t; typedef struct {int x; logic [3:0] y;} us_t;
 function automatic tab_t mk(int k); for (int i = 0; i < 4; i++) mk[i] = 8'(i * k); endfunction localparam tab_t PT = mk(7); parameter int PI [0:2] = '{3{4}}; endpackage
module rom #(parameter logic [7:0] D [4] = '{8'd1, 8'd2, 8'd3, 8'd4}, parameter int N = 2, parameter int M [1:0][2:0] = '{default: 9}) (input logic [1:0] a, output logic [7:0] q);
  assign q = D[a]; localparam int S = D[1] + D[3]; logic [S-1:0] v; localparam logic [7:0] E [4] = D; int k = 1;
  initial #1 $display("%m %0d %0d %0d %0d q=%0d S=%0d %0d %0d N=%0d M=%0d %0d %0d E=%0d %0d", D[0], D[1], D[2], D[3], q, S, $bits(v), $size(D), N, M[1][2], M[0][0], M[k][1], E[k], E[3]);
  if (D[0] == 1) initial #2 $display("one %0d", N); endmodule
module param2;
  import tp::*;
  function automatic tab_t squares(); for (int i = 0; i < 4; i++) squares[i] = 8'(i * i); endfunction
  function automatic logic signed [15:0] sg(int i); return -i; endfunction
  localparam tab_t T = squares(); localparam tab_t T2 = T, T3 = mk(3), T4 = 1 ? mk(2) : T; localparam int B = 2; localparam int L [4] = '{1: 5, 3: B * 4, default: 7}; localparam int L2 [0:1][0:1] = '{'{1, 2}, '{default: 3}}; localparam logic [1:0] D3 [3:1] = '{3: 1, 2: 2, 1: 3};
  typedef int big_t [256]; function automatic big_t mkb(); for (int i = 0; i < 256; i++) mkb[i] = i * i - 5; endfunction localparam big_t BT = mkb(); localparam logic [99:0] W [2] = '{100'h1, {4'hf, 96'h2}};
  wire [7:0] q [0:9]; int j = 3; logic [7:0] vv [4] = T3;
  rom #(.D('{8'd11, 8'd12, 8'd13, 8'd14})) u0 (.a(2'd2), .q(q[0])); rom u1 (2'd1, q[1]); rom #(T, 5) u2 (2'd3, q[2]); rom #(.D(squares()), .M('{'{1,2,3},'{4,5,6}})) u3 (2'd3, q[3]);
  rom #(.D('{default: 8'd6})) u4 (2'd3, q[4]); rom #(.D('{0: 1, default: B + 1})) u5 (2'd3, q[5]); rom #(.D(PT)) u6 (2'd3, q[6]); rom #(.D(tab_t'{4, 3, 2, 1})) u7 (2'd3, q[7]); rom #(.D('{4{8'h7}}), .N(PI[1])) u8 (2'd3, q[8]);
  for (genvar g = 0; g < 2; g++) begin : gg wire [7:0] z; rom #(.D('{g, g + 1, g * 5, L[g]})) r (2'd2, z); end
  initial begin #10 $display("%0d %0d %0d %0d", T[3], T[j], T2[2], T3[3]); $display("%0d %0d %0d %0d", L[0], L[1], L[3], L[j]); $display("%0d %0d %0d %0d", L2[0][1], L2[1][0], L2[1][1], T4[1]); $display("%0d %0d %0d", D3[3], D3[2], D3[j]); $display("%0d %0d %0d %h", BT[255], BT[0], BT[j * 10], W[1]); $display("%0d", vv[2]); end
endmodule
