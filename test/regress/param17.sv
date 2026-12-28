// Parameters with a value from the command line
module param17_sub #(parameter N = 1, parameter real R = 1.5,
                     parameter string S = "def", parameter [7:0] V = 3,
                     parameter M = N * 2)();
  initial #0 $display("%m N=%0d R=%g S=%s V=%h M=%0d", N, R, S, V, M);
endmodule

module param17;
  parameter N = 4;
  parameter int K = 2;
  parameter U = "abc";
  param17_sub u1();
  param17_sub #(7) u2();
  genvar i;
  for (i = 0; i < K; i = i + 1) begin : g
    param17_sub u();
  end
  initial $display("top N=%0d K=%0d U=%0s %0d", N, K, U, $bits(U));
endmodule
