module cast5;
  typedef enum logic [1:0] {A, B, C} e_t;
  typedef logic [3:0] n_t;
  typedef logic signed [3:0] sn_t;
  typedef struct packed { logic [3:0] a; bit [3:0] b; } s_t;
  parameter W = 6;
  int errors = 0;
  `define CHECK(n, a, b) if ((a) !== (b)) begin errors++; $display("FAIL %0d got %h expected %h", n, a, b); end
  localparam e_t LE = e_t'(2);
  localparam LI = int'(3.7);
  localparam LS = signed'(4'hf);
  localparam LW = W'(9'h1ff);
  localparam LN = n_t'(8'h5a);
  localparam real LR = real'(7) / 2;
  logic [LW-1:0] sized;
  e_t e; n_t n; sn_t sn; s_t s; int i; logic [15:0] w; logic [99:0] big;
  real r; bit b; byte by; time t; logic [7:0] a8; logic signed [7:0] s8;
  wire [15:0] cw;
  int calls = 0;
  function automatic int f(int x); calls++; return x; endfunction
  assign cw = 16'(signed'(a8));
  logic [15:0] cc;
  always_comb cc = shortint'(s8) + unsigned'(n);
  function automatic int cf(int x); return byte'(x) + int'(2.5); endfunction
  localparam LF = cf(511);
  initial begin
    e = e_t'(2); `CHECK(1, e, C)
    `CHECK(2, LE, C)
    `CHECK(3, LI, 4)
    `CHECK(4, LS, -1)
    `CHECK(5, $bits(LS), 4)
    `CHECK(6, LW, 6'h3f)
    `CHECK(7, LN, 4'ha)
    `CHECK(8, LR == 3.5, 1'b1)
    w = n_t'(8'hff); `CHECK(9, w, 16'h000f)
    w = sn_t'(8'hff); `CHECK(10, w, 16'hffff)
    i = signed'(4'hf); `CHECK(11, i, -1)
    i = unsigned'(-4'sd1); `CHECK(12, i, 15)
    i = int'(3.7); `CHECK(13, i, 4)
    i = int'(-2.5); `CHECK(14, i, -3)
    i = int'(8'hff); `CHECK(15, i, 255)
    i = int'(8'shff); `CHECK(16, i, -1)
    i = byte'(511); `CHECK(17, i, -1)
    i = int'(8'bx1z1_0101); `CHECK(18, i, 32'h55)
    w = logic'(4'b1010); `CHECK(19, w, 16'h0)
    w = bit'(1'bx); `CHECK(20, w, 16'h0)
    w = integer'(1'bx); `CHECK(21, w, 16'b0000_0000_0000_000x)
    // Operand has the width of the result
    a8 = 8'hff;
    w = int'(a8 + 8'h01); `CHECK(22, w, 16'h100)
    w = 16'(a8 + 8'h01); `CHECK(23, w, 16'h100)
    w = 16'(a8) + 8'h01; `CHECK(24, w, 16'h100)
    r = real'(a8); `CHECK(25, r == 255.0, 1'b1)
    r = real'(8'shff); `CHECK(26, r == -1.0, 1'b1)
    big = 100'(8'sh80); `CHECK(27, big, {92'hfffffffffffffffffffffff, 8'h80})
    big = 100'(8'h80); `CHECK(28, big, {92'h0, 8'h80})
    big = W'(100'h3_ffffffff_ffffffff); `CHECK(29, big, 100'h3f)
    s = s_t'(8'b1x01_1x01); `CHECK(30, s, 8'b1x01_1x01)
    w = 4'(3.6); `CHECK(31, w, 4)
    `CHECK(32, (3)'(4'hf), 3'h7)
    `CHECK(33, (W-4)'(4'hf), 2'h3)
    `CHECK(34, LF, 2)
    `CHECK(35, $bits(sized), 63)
    i = byte'(f(300)); `CHECK(36, i, 44)
    `CHECK(37, calls, 1)
    s8 = -5; n = 4'hf; #1;
    `CHECK(38, cw, 16'hffff)
    `CHECK(39, cc, 16'd10)
    if (e_t'(2) == e) ; else begin errors++; $display("FAIL 40"); end
    e = e_t'(e + 1); `CHECK(41, e, 2'd3)
    `CHECK(42, unsigned'(4'shf) > 4'sd0, 1'b1)
    `CHECK(43, signed'(4'hf) < 4'sd0, 1'b1)
    t = time'(-1); `CHECK(44, t > 0, 1'b1)
    w = 16'(4'(signed'(4'h8))); `CHECK(45, w, 16'hfff8)
    w = 16'(e); `CHECK(46, w, 16'd3)
    w = {4'(8'hab), n_t'(8'hcd)}; `CHECK(47, w, 16'h00bd)
    case (e_t'(1)) B: ; default: begin errors++; $display("FAIL 48"); end endcase
    $display("%0d %0d %b", int'(-1), n_t'(-1), 3'(5));
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
    $finish;
  end
endmodule
