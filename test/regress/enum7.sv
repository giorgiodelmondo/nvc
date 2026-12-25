module enum7;
  typedef enum logic [3:0] { A = 5, B, C, D = 1, E, F } e1_t;
  typedef enum { G, H, I } e2_t;
  localparam Z = 3;
  typedef enum int { J = Z + 1, K, L } e3_t;

  initial begin
    if (B != 6 || C != 7 || E != 2 || F != 3)
      $fatal(1, "%d %d %d %d", B, C, E, F);
    if (G != 0 || H != 1 || I != 2)
      $fatal(1, "%d %d %d", G, H, I);
    if (J != 4 || K != 5 || L != 6)
      $fatal(1, "%d %d %d", J, K, L);
    $display("PASSED");
  end
endmodule
