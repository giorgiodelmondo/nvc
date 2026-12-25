// Random numbers and distributions
module urandom1;
  integer s, a, i, n, first, sum, fail; reg [31:0] u, v; reg [63:0] w;
  initial begin
    fail = 0; n = 0; first = 0; sum = 0;
    for (i = 0; i < 1000; i = i + 1) begin
      u = $urandom; if (u[31]) n = n + 1; if ($urandom < 0) fail = 1;
      v = $urandom_range(9, 5); if (v < 5 || v > 9) fail = 2; if (v == 9) first = first + 1;
      v = $urandom_range(5, 9); if (v < 5 || v > 9) fail = 3;
      v = $urandom_range(3); if (v > 3) fail = 4;
      v = $urandom_range(32'hffffffff, 32'hfffffff0); if (v < 32'hfffffff0) fail = 5;
    end
    if (n < 300 || n > 700 || first < 100 || first > 300) fail = 6;
    w = $urandom; if (w[63:32] !== 0) fail = 7;
    u = $urandom(12); v = $urandom(12); if (u !== v) fail = 8;
    v = $urandom; if (u === v) fail = 9;
    s = 7;
    for (i = 0; i < 2000; i = i + 1) begin
      a = $dist_uniform(s, -5, 9); if (a < -5 || a > 9) fail = 10;
      sum = sum + $dist_normal(s, 100, 10);
    end
    if (sum / 2000 < 95 || sum / 2000 > 105) fail = 11;
    s = 1; $write("%0d", $random(s)); $write(" %0d", $random(s)); $display(" %0d", s);
    s = 1; $write("%0d ", $dist_uniform(s, 0, 100)); $write("%0d ", $dist_normal(s, 0, 100));
    $write("%0d ", $dist_exponential(s, 100)); $write("%0d ", $dist_poisson(s, 100));
    $write("%0d ", $dist_chi_square(s, 100)); $write("%0d ", $dist_t(s, 100)); $write("%0d ", $dist_erlang(s, 3, 100));
    $display("%0d", s);
    $display("fail=%0d", fail);
  end
endmodule
