// The default item of an assignment pattern in functions
package constpat2_pkg;
  typedef struct packed { logic o; logic [2:0] q; } r_t;
  typedef struct { logic [3:0] a, b; } u_t;
  typedef logic [3:0] arr_t [3];
  function automatic r_t f1(input logic v);
    return '{default: v};
  endfunction
  function automatic r_t f2(input logic v);
    f2 = '{o: ~v, default: 3'd5};
  endfunction
  function automatic r_t f3(input logic v);
    r_t r = r_t'{default: v};
    return r;
  endfunction
  function automatic u_t f4(input logic [3:0] v);
    return '{b: v, default: 4'd1};
  endfunction
  function automatic arr_t f5(input logic [3:0] v);
    return '{1: v, default: 4'd2};
  endfunction
  function automatic void f6(input logic v, output r_t r);
    r = '{default: v};
  endfunction
endpackage

module constpat2;
  import constpat2_pkg::*;

  function automatic logic [3:0][1:0] m1(input logic [1:0] v);
    return '{default: v};
  endfunction

  function automatic r_t unused();
    return '{default: 1'b0};
  endfunction

  localparam r_t K = f1(1'b1), L = f2(1'b1);
  localparam logic [3:0][1:0] M = m1(2'b10);
  logic one = 1'b1;
  r_t r;
  u_t u;
  arr_t a;

  initial begin
    $display("%b %b %b", K, L, M);
    f6(one, r);
    u = f4(4'd7);
    a = f5(4'd9);
    $display("%b %b %b %b %b", f1(one), f2(one), f3(one), r, m1(2'b01));
    $display("%0d %0d %0d %0d %0d", u.a, u.b, a[0], a[1], a[2]);
    $finish;
  end
endmodule
