// Signedness of packed arrays with a named signed element type, see
// 1800-2023 section 7.4.1
module signed11;
  typedef logic signed [7:0] byte_t;
  typedef byte_t [1:0] pair_t;
  typedef pair_t [1:0] quad_t;
  typedef bit signed [1:0][3:0] nib_t;
  typedef struct packed { pair_t v; byte_t w; } rec_t;

  pair_t p = {-8'sd1, 8'sd2};
  quad_t q = {-8'sd3, 8'sd4, 8'sd5, -8'sd6};
  nib_t  n = 8'h9f;
  nib_t [1:0] na = 16'h9f_01;
  pair_t arr [0:1];
  rec_t  r = {-8'sd1, 8'sd2, -8'sd7};
  localparam rec_t L = {-8'sd1, 8'sd2, -8'sd7};
  int errors = 0;

  task check(input int line, input longint got, want);
    if (got !== want) begin
      $display("line %0d: got %0d expected %0d", line, got, want);
      errors = errors + 1;
    end
  endtask

  function automatic longint elem(input pair_t x, input int i);
    return x[i];
  endfunction

  initial begin
    arr[1] = {8'sd7, -8'sd8};
    check(1, p, 16'hff02);           // The whole array is unsigned
    check(2, p[1], -1);
    check(3, p[0], 2);
    check(4, p[1] < p[0], 1);
    check(5, p[1][7:4], 15);         // Selects of the element are not
    check(6, p[1][7], 1);
    check(7, q[1], 16'hfd04);        // Elements which are unsigned arrays
    check(8, q[1][1], -3);
    check(9, q[0][0], -6);
    check(10, n, -97);
    check(11, n[0], 15);
    check(12, na[1], -97);
    check(13, na[1][1], 9);
    check(14, arr[1], 16'h07f8);
    check(15, arr[1][0], -8);
    check(16, r.v[1], -1);
    check(17, r.v, 16'hff02);
    check(18, r.w, -7);
    check(19, L.v[1], -1);
    check(20, elem(p, 1), -1);
    check(21, p[1] >>> 1, -1);
    check(22, p[1] + 32'sd1, 0);
    check(23, p[1] + 32'd1, 256);  // Unsigned context
    if (errors == 0) $display("PASSED"); else $display("FAILED %0d", errors);
  end
endmodule
