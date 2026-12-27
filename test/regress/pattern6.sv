// Data types as keys of assignment patterns, see 1800-2023 section 10.9
package pattern6_pack;
  typedef logic [7:0] byte_t;
  typedef struct packed { byte_t hi; byte_t lo; } pair_t;
  localparam int IDX = 2;
endpackage

module pattern6_sub #(parameter type T = int, parameter type K = int,
                      parameter T INIT = '{default: 0});
  T v, w;
  initial begin
    v = '{K: 7, default: 1};
    w = '{int: 3, default: 0};
  end
endmodule

module pattern6;
  import pattern6_pack::*;

  typedef struct packed { logic [3:0] a; int b; } s1_t;
  typedef struct packed { logic [7:0] x; int y; logic f; } in_t;
  typedef struct packed { in_t i; int n; logic [2:0] g; in_t [1:0] p; } out_t;
  typedef struct { int i; string s; shortint h; int q[3]; } mix_t;
  typedef enum logic [1:0] { RED, GREEN, BLUE } col_t;
  typedef struct packed { col_t c; logic [1:0] l; col_t d; } en_t;
  typedef int row_t[2];
  typedef byte_t [1:0] vec_t;
  typedef struct packed { logic int_t; int k; } name_t;
  typedef int int_t;

  s1_t s1;
  out_t o;
  mix_t m;
  en_t e;
  name_t nt;
  int a[4], b[3][2];
  pair_t pr, prs[2];
  byte_t [3:0] v4;
  in_t arr[3];
  int calls = 0;
  logic failed = 0;

  localparam s1_t LS = '{int: 9, default: 2};
  localparam int LA[3] = '{int: 4};
  localparam int LB[2][2] = '{1: '{8, 9}, int: 5};
  localparam in_t LC[2] = '{int: 6, default: 1};
  localparam in_t LE[2] = '{default: 5};
  localparam in_t LD[2] = '{in_t: '{1, 2, 0}};

  pattern6_sub #(.T(s1_t), .K(int)) u1();
  pattern6_sub #(.T(in_t), .K(logic), .INIT('{int: 5, logic: 1, default: 2})) u2();
  pattern6_sub #(.T(vec_t), .K(pattern6_pack::byte_t)) u3();

  function automatic int next();
    return ++calls;
  endfunction

  task check(input int num, input logic ok);
    if (!ok) begin
      $display("FAILED %0d", num);
      failed = 1;
    end
  endtask

  initial begin
    s1 = '{int: 7, default: 1'b0};
    check(1, s1.b == 7 && s1.a === 0);
    // The order does not matter and a name goes before a type
    s1 = '{default: 1, int: 7, b: 3};
    check(2, s1.b == 3 && s1.a === 1);
    // The last type which matches is used
    s1 = '{int: 7, default: 0, int_t: 8};
    check(3, s1.b == 8);
    // Without default if all the members have a value
    s1 = '{a: 5, int: 4};
    check(4, s1.a === 5 && s1.b == 4);
    // Applied to the members of nested structures
    o = '{int: 11, logic: 1, default: 2};
    check(5, o.i.x === 2 && o.i.y == 11 && o.i.f === 1);
    check(6, o.n == 11 && o.g === 2);
    check(7, o.p[0].y == 11 && o.p[1].f === 1 && o.p[1].x === 2);
    // The type of a nested structure
    o = '{in_t: '{x: 3, int: 5, default: 0}, default: 1, int: 6};
    check(8, o.i.x === 3 && o.i.y == 5 && o.i.f === 0 && o.n == 6);
    check(9, o.g === 1 && o.p[1].y == 5 && o.p[0].x === 3);
    m = '{int: 2, string: "ab", default: 9};
    check(10, m.i == 2 && m.s == "ab" && m.h == 9);
    check(11, m.q[0] == 2 && m.q[1] == 2 && m.q[2] == 2);
    // An enumeration is not the same as its base type
    e = '{col_t: BLUE, default: 1};
    check(12, e.c == BLUE && e.l === 1 && e.d == BLUE);
    // The name of a member hides that of a type
    nt = '{int_t: 1, default: 5};
    check(13, nt.int_t === 1 && nt.k == 5);
    // Arrays
    a = '{int: 3};
    check(14, a[0] == 3 && a[3] == 3);
    a = '{1: 5, int: 3};
    check(15, a[0] == 3 && a[1] == 5 && a[2] == 3);
    a = '{IDX: 5, default: 3};
    check(16, a[1] == 3 && a[2] == 5);
    b = '{int: 4};
    check(17, b[0][0] == 4 && b[2][1] == 4);
    b = '{1: '{7, 8}, row_t: '{1, 2}};
    check(18, b[0][0] == 1 && b[0][1] == 2 && b[1][0] == 7 && b[2][1] == 2);
    pr = '{pattern6_pack::byte_t: 8'h5a};
    check(19, pr === 16'h5a5a);
    prs = '{pair_t: '{1, 2}};
    check(20, prs[0] === 16'h0102 && prs[1] === 16'h0102);
    v4 = '{byte_t: 8'h33};
    check(21, v4 === 32'h33333333);
    s1.a = '{logic: 1'b1};
    check(22, s1.a === 4'b1111);
    arr = '{int: 6, logic: 0, default: 1};
    check(23, arr[2].x === 1 && arr[0].y == 6 && arr[1].f === 0);
    arr = '{0: '{1, 2, 0}, default: '{int: 4, default: 0}};
    check(24, arr[0].y == 2 && arr[1].y == 4 && arr[2].x === 0);
    s1 = '{default: 6, int: next()};
    check(25, s1.a === 6 && s1.b == 1 && calls == 1);
    s1 = s1_t'{type(s1.b): 12, default: 3};
    check(26, s1.a === 3 && s1.b == 12);
    // Constants
    check(30, LS.a === 2 && LS.b == 9);
    check(31, LA[0] == 4 && LA[2] == 4);
    check(32, LB[0][0] == 5 && LB[0][1] == 5 && LB[1][0] == 8 && LB[1][1] == 9);
    check(33, LC[1].x === 1 && LC[0].y == 6 && LC[1].f === 1);
    check(34, LD[0].x === 1 && LD[1].y == 2 && LD[1].f === 0);
    check(35, LE[0].x === 5 && LE[1].y == 5 && LE[1].f === 1);
    // Type parameters
    #1;
    check(40, u1.v.a === 1 && u1.v.b == 7 && u1.w.b == 3 && u1.w.a === 0);
    check(41, u2.v.x === 1 && u2.v.y == 1 && u2.v.f === 1 && u2.w.y == 3);
    check(42, u3.v === 16'h0707 && u3.w === 0);
    check(43, u2.INIT.x === 2 && u2.INIT.y == 5 && u2.INIT.f === 1);
    if (!failed) $display("PASSED");
  end
endmodule
