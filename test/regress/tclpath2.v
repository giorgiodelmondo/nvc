module sub (input a, input A, output [3:0] Q, output [3:0] q);
  parameter P = 1;
  localparam p = 2;
  reg Clk = 0;
  assign Q = {4{a}};
  assign q = {4{A}};
endmodule

module tclpath2;
  reg a = 0, A = 1;                     // 10
  reg Only = 1;
  reg CLK = 0;
  wire [3:0] q1, Q2, x1, X2;
  localparam clk = 7;

  sub u(a, A, q1, Q2);
  sub U(A, a, x1, X2);
  sub Other(1'b1, 1'b0, , );

  initial begin : blk
    integer k, K;
    k = 5;
    K = 6;
    #10 a = ~a;
  end
endmodule
