package typename1_pkg;
  typedef struct packed { logic [3:0] a; bit b; } pair_t;
endpackage

module typename1_sub #(parameter type T = int, int W = 3) (input T x);
  logic [W-1:0] v;
  initial #1 $display("%s|%s|%s", $typename(T), $typename(x), $typename(v));
endmodule

module typename1;
  import typename1_pkg::*;
  typedef logic [7:0] byte_t;
  typedef enum logic [1:0] { A, B = 2 } e_t;
  typedef int three_t [3];

  int                i;
  int unsigned       u;
  byte               b;
  logic              l;
  bit [2:0]          b3;
  logic signed [4:0] s5;
  byte_t             bt;
  byte_t [1:0]       bb;
  e_t                e, ea[2];
  pair_t             p;
  int                m[2][3];
  three_t            a3;
  int                d[];
  string             s;
  real               r;
  shortreal          sr;

  localparam string NAME = $typename(e_t);

  typename1_sub                  s1(i);
  typename1_sub #(byte_t, 5)     s2(bt);

  if ($typename(byte_t) == "logic[7:0]")
    initial #2 $display("generate %s", NAME);

  initial begin
    $display("%s %s %s %s", $typename(i), $typename(u), $typename(b),
             $typename(l));
    $display("%s %s %s %s", $typename(b3), $typename(s5), $typename(bt),
             $typename(bb));
    $display("%s %s", $typename(e), $typename(ea));
    $display("%s", $typename(p));
    $display("%s %s %s %s", $typename(m), $typename(m[0]),
             $typename(m[0][1]), $typename(m[0][1][3]));
    $display("%s %s", $typename(a3), $typename(d));
    $display("%s %s %s", $typename(s), $typename(r), $typename(sr));
    $display("%s", $typename(logic [3:0]));
  end
endmodule
