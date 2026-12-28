module inv #(parameter W = 8, type T = int) (input logic [W-1:0] a, output logic [W-1:0] y);
  import "DPI-C" dpi2_bits = function void f(input bit [W-1:0] a, output bit [W-1:0] b,
                                             inout bit [W-1:0] c, input int n);
  import "DPI-C" dpi1_add = function T add(T a, T b);
  bit [W-1:0] z, t;
  always_comb begin
    f(a, z, t, W);
    y = z;
  end
  function int width(int n);
    return add(n, W);
  endfunction
endmodule

module dpi2;
  typedef enum { RED, GREEN, BLUE } color_t;
  typedef struct packed { logic [3:0] a; bit [2:0] b; } pair_t;
  import "DPI-C" dpi2_bits = function void bits8(bit [7:0] a, output bit [7:0] b, inout bit [7:0] c, input int n);
  import "DPI-C" dpi2_bits = function void bits64(bit [63:0] a, output bit [63:0] b, inout bit [63:0] c, input int n);
  import "DPI-C" dpi2_bits = function void bits100(bit [99:0] a, output bit [99:0] b, inout bit [99:0] c, input int n);
  import "DPI-C" dpi2_logic = function void logic33(logic [32:0] a, output logic [32:0] b, inout logic [32:0] c, input int n);
  import "DPI-C" dpi2_logic = function void logic200(logic [199:0] a, output logic [199:0] b, inout logic [199:0] c, input int n);
  import "DPI-C" dpi2_logic = function void integer32(integer a, output integer b, inout integer c, input int n);
  import "DPI-C" dpi2_logic = function void pair(pair_t, output pair_t, inout pair_t, input int);
  import "DPI-C" function void dpi2_reverse(logic [69:0] a, output logic [69:0] b, input int n);
  import "DPI-C" function void dpi2_swap(bit [95:0] a, output bit [95:0] b, input int n, input int part);
  import "DPI-C" function void dpi2_swap4(logic [95:0] a, output logic [95:0] b, input int n, input int part);
  import "DPI-C" function color_t dpi2_color(color_t c, output color_t n);
  import "DPI-C" function int dpi2_seventy(
    input int a0, output int b0, input int a1, output int b1, input int a2, output int b2,
    input int a3, output int b3, input int a4, output int b4, input int a5, output int b5,
    input int a6, output int b6, input int a7, output int b7, input int a8, output int b8,
    input int a9, output int b9, input int a10, output int b10, input int a11, output int b11,
    input int a12, output int b12, input int a13, output int b13, input int a14, output int b14,
    input int a15, output int b15, input int a16, output int b16, input int a17, output int b17,
    input int a18, output int b18, input int a19, output int b19, input int a20, output int b20,
    input int a21, output int b21, input int a22, output int b22, input int a23, output int b23,
    input int a24, output int b24, input int a25, output int b25, input int a26, output int b26,
    input int a27, output int b27, input int a28, output int b28, input int a29, output int b29,
    input int a30, output int b30, input int a31, output int b31, input int a32, output int b32,
    input int a33, output int b33, input int a34, output int b34);

  bit [7:0] v1, v2;
  bit [63:0] w1, w2;
  bit [99:0] q1, q2;
  logic [32:0] g1, g2;
  logic [199:0] h1, h2;
  logic [69:0] rev;
  logic [95:0] sw;
  integer k1, k2;
  pair_t p1, p2, p3;
  color_t c1, c2;
  int r[35];

  logic [7:0] a1, y1;
  logic [99:0] a2, y2;
  inv u1(a1, y1);
  inv #(100, longint) u2(a2, y2);

  initial begin
    v2 = 8'hff;
    bits8(8'h12, v1, v2, 8);
    $display("%h %h", v1, v2);
    w2 = 1;
    bits64(64'h123456789abcdef0, w1, w2, 64);
    $display("%h %h", w1, w2);
    q2 = 1;
    bits100(100'h923456789abcdef0123456789, q1, q2, 100);
    $display("%h %h", q1, q2);
    logic33(33'h1_x23z_5678, g1, g2, 33);
    $display("%h %h", g1, g2);
    logic200({4'bxz01, 196'h923456789abcdef0123456789}, h1, h2, 200);
    $display("%b %h %b %h", h1[199:196], h1[195:0], h2[199:196], h2[195:0]);
    integer32(-5, k1, k2, 32);
    $display("%0d %0d", k1, k2);
    p1 = '{4'b10xz, 3'b101};
    pair(p1, p2, p3, 7);
    $display("%b %b", p2, p3);
    dpi2_reverse({4'b01xz, 66'h1}, rev, 70);
    $display("%b", rev);
    dpi2_swap(96'h0123456789abcdef01234567, sw, 96, 8);
    $display("%h", sw);
    dpi2_swap(96'h0123456789abcdef01234567, sw, 96, 24);
    $display("%h", sw);
    dpi2_swap4(96'h0123456xz9abcdef01234567, sw, 96, 12);
    $display("%h", sw);
    c1 = dpi2_color(GREEN, c2);
    $display("%s %s", c1.name, c2.name);
    $display("%0d", dpi2_seventy(
      1, r[0], 2, r[1], 3, r[2], 4, r[3], 5, r[4],
      6, r[5], 7, r[6], 8, r[7], 9, r[8], 10, r[9],
      11, r[10], 12, r[11], 13, r[12], 14, r[13], 15, r[14],
      16, r[15], 17, r[16], 18, r[17], 19, r[18], 20, r[19],
      21, r[20], 22, r[21], 23, r[22], 24, r[23], 25, r[24],
      26, r[25], 27, r[26], 28, r[27], 29, r[28], 30, r[29],
      31, r[30], 32, r[31], 33, r[32], 34, r[33], 35, r[34]));
    $display("%p", r);
    a1 = 8'h0f;
    a2 = 5;
    #1 $display("%h %h", y1, y2);
    a1 = 8'hx1;
    #1 $display("%h %0d %0d", y1, u1.width(1), u2.width(1));
  end
endmodule
