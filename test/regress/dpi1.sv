module dpi1;
  import "DPI-C" function int dpi1_add(input int a, input int b);
  import "DPI-C" dpi1_add = function int \+ (int a = 5, b = 6);
  import "DPI-C" function byte dpi1_byte(byte a, output byte b, inout byte c);
  import "DPI-C" pure function byte unsigned dpi1_ubyte(input byte unsigned a);
  import "DPI-C" function shortint dpi1_shortint(shortint a, output shortint b, inout shortint c);
  import "DPI-C" function shortint unsigned dpi1_ushortint(shortint unsigned a);
  import "DPI-C" function int dpi1_int(int a, output int b, inout int c);
  import "DPI-C" function int unsigned dpi1_uint(int unsigned);
  import "DPI-C" function longint dpi1_longint(longint a, output longint b, inout longint c);
  import "DPI-C" function real dpi1_real(real a, output real b, inout real c);
  import "DPI-C" function shortreal dpi1_shortreal(shortreal a, output shortreal b, inout shortreal c);
  import "DPI-C" function string dpi1_string(string a, output string b, inout string c);
  import "DPI-C" function string dpi1_null();
  import "DPI-C" function chandle dpi1_chandle(chandle a, output chandle b, inout chandle c);
  import "DPI-C" function bit dpi1_bit(bit a, output bit b, inout bit c);
  import "DPI-C" function logic dpi1_logic(logic a, output logic b, inout logic c);
  import "DPI-C" function real dpi1_many(int a, real b, byte c, shortreal d, longint e, shortint f,
                                         real g, int h, string i, logic j, real k, int l);
  import "DPI-C" context task dpi1_task(int a, output int b);
  import "DPI-C" function real sqrt(real x);     // From the C library

  byte b1, b2;
  shortint s1, s2;
  int i1, i2;
  longint l1, l2;
  real r1, r2;
  shortreal f1, f2;
  string t1, t2;
  chandle c1, c2, c3;
  bit x1, x2;
  logic y1, y2;
  logic [3:0] n;
  int arr[3];

  initial begin
    $display("%0d %0d %0d", dpi1_add(3, 4), dpi1_add(.b(-5), .a(1)), \+ (1));
    b2 = 5;
    $display("%0d %0d %0d", dpi1_byte(-7, b1, b2), b1, b2);
    $display("%0d %0d", dpi1_ubyte(200), dpi1_ubyte(255));
    s2 = 5;
    $display("%0d %0d %0d", dpi1_shortint(-700, s1, s2), s1, s2);
    $display("%0d", dpi1_ushortint(60000));
    i2 = 5;
    $display("%0d %0d %0d", dpi1_int(-70000, i1, i2), i1, i2);
    $display("%0d", dpi1_uint(32'hfffffff0));
    l2 = 5;
    $display("%0d %0d %0d", dpi1_longint(-64'sd70000000000, l1, l2), l1, l2);
    r2 = 5;
    $display("%g %g %g", dpi1_real(-7.25, r1, r2), r1, r2);
    f2 = 5;
    $display("%g %g %g", dpi1_shortreal(-7.25, f1, f2), f1, f2);
    t2 = "in";
    $display("%s %s %s", dpi1_string("hello", t1, t2), t1, t2);
    void'(dpi1_string("again", t2, t1));
    $display("%s %s [%s]", t1, t2, dpi1_null());
    c3 = dpi1_chandle(null, c1, c2);
    $display("%b %b %b", c1 == null, c2 != null, c3 == c2);
    x2 = 1;
    $display("%b %b %b", dpi1_bit(1, x1, x2), x1, x2);
    $display("%b", dpi1_logic(1'bx, y1, y2));
    $display("%b %b %b", y1, y2, dpi1_logic(1'bz, y1, y2));
    $display("%b %b", y1, dpi1_logic(1'b1, y1, y2));
    $display("%g", dpi1_many(-1, 2.5, -3, 4.5, -5, -6, 7.5, 8, "nine", 1'bx, 11.5, -12));
    dpi1_task(14, i1);
    dpi1_task(7, n);          // The value is truncated
    dpi1_task(2, arr[1]);
    $display("%0d %0d %p", i1, n, arr);
    $display("%0d", dpi1_add(4'b1x0z, 0));
    $display("%g", sqrt(6.25));
  end
endmodule
