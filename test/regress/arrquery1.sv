// Array query functions, 1800-2023 section 20.7
module sub #(parameter type T = logic, parameter int W = 4)
            (input T a, output int n);
  logic [W-1:0] v [0:2*W-1];
  assign n = $size(T) * 100 + $size(v) * 10 + $size(v, 2);
endmodule

module arrquery1;
  typedef logic [15:0] mem_t [0:3];
  typedef struct packed { logic [4:0] a; logic [1:0][3:0] b; } st_t;
  typedef enum logic [2:0] { A, B } en_t;
  logic [7:0] m [5];
  logic [0:7] up;
  logic [1:0][11:4] pk;
  logic [3:-2] neg;
  int i;
  byte by;
  logic s;
  real r;
  mem_t tm;
  mem_t tm2 [2];
  st_t st;
  st_t [2:0] sta;
  en_t e;
  localparam N = $size(m);
  logic [$left(pk, 2):$low(pk, 2)] derived;
  int n1, n2;
  sub u1 (.a(1'b0), .n(n1));
  sub #(.T(st_t), .W(8)) u2 (.a('0), .n(n2));
  int errors = 0;
  integer x;

  task check(input logic ok, input int n);
    if (ok !== 1'b1) begin
      $display("FAILED %0d", n);
      errors++;
    end
  endtask

  initial begin
    check(N == 5 && $size(m) == 5 && $size(m, 1) == 5 && $size(m, 2) == 8, 1);
    check($left(m) == 0 && $right(m) == 4 && $low(m) == 0 && $high(m) == 4 && $increment(m) == -1, 2);
    check($left(m, 2) == 7 && $right(m, 2) == 0 && $increment(m, 2) == 1, 3);
    check($dimensions(m) == 2 && $unpacked_dimensions(m) == 1, 4);
    check($size(m[0]) == 8 && $left(m[i]) == 7 && $dimensions(m[1]) == 1 && $unpacked_dimensions(m[1]) == 0, 5);
    check($left(up) == 0 && $right(up) == 7 && $size(up) == 8 && $increment(up) == -1, 6);
    check($size(pk) == 2 && $size(pk, 2) == 8 && $left(pk, 2) == 11 && $right(pk, 2) == 4 && $low(pk[0]) == 4, 7);
    check($left(neg) == 3 && $right(neg) == -2 && $low(neg) == -2 && $high(neg) == 3 && $size(neg) == 6, 8);
    check($size(i) == 32 && $left(i) == 31 && $right(i) == 0 && $size(by) == 8 && $dimensions(i) == 1, 9);
    check($dimensions(s) == 1 && $size(s) == 1 && $dimensions(r) == 0 && $dimensions(m[0][1]) == 1, 10);
    x = $size(m, 3);
    check(x === 'x, 11);
    check($size(tm) == 4 && $size(tm, 2) == 16 && $size(mem_t) == 4 && $right(mem_t) == 3 && $dimensions(mem_t) == 2, 12);
    check($size(tm2) == 2 && $size(tm2, 2) == 4 && $size(tm2, 3) == 16 && $unpacked_dimensions(tm2) == 2 && $dimensions(tm2) == 3, 13);
    check($size(st) == 13 && $left(st) == 12 && $size(st.b) == 2 && $size(st.b, 2) == 4, 14);
    check($size(sta) == 3 && $dimensions(sta) == 1 && $size(sta[1]) == 13 && $dimensions(st) == 1 && $size(sta[1].a) == 5, 15);
    check($size(e) == 3 && $size(en_t) == 3 && $size(logic [6:2]) == 5 && $left(logic [6:2]) == 6, 16);
    check($bits(derived) == 8 && $right(derived) == 4, 17);
    check(n1 == 184 && n2 == 1300 + 160 + 8, 18);
    for (i = $low(m); i <= $high(m); i++)
      m[i] = 8'(i * 3);
    check(m[4] === 8'd12, 19);
    if (errors == 0)
      $display("PASSED");
    $finish;
  end
endmodule
