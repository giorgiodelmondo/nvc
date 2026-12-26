// Unpacked structures

package ustruct1_pkg;
  typedef struct {
    logic [7:0] a;
    bit [3:0]   b;
    logic       v [3];
  } item_t;

  function automatic item_t make(input logic [7:0] a);
    item_t r;
    r = '{a: a, b: a[3:0], v: '{1, 0, a[0]}};
    return r;
  endfunction
endpackage

module ustruct1_sub #(parameter type T = logic)
    (input T i, output T o);
  assign o = i;
endmodule

module ustruct1;
  import ustruct1_pkg::*;

  int fails = 0;
  task check(input logic [63:0] got, want, input int n);
    if (got !== want) begin
      $display("FAILED %0d: got %h want %h", n, got, want);
      fails++;
    end
  endtask

  typedef struct { logic [7:0] a; int b; } u_t;
  typedef struct { u_t x; int y; } nest_t;

  u_t u, v, arr [3];
  nest_t n;
  item_t p, q, r;
  int i;
  ustruct1_sub #(item_t) s (p, q);

  always_comb begin
    r = q;
    r.a = r.a + 1;
  end

  function automatic nest_t change(nest_t x, int y);
    x.x.b = y;
    x.y++;
    return x;
  endfunction

  initial begin
    // Default values of four-state and two-state members
    check(u.a, 8'hxx, 1); check(u.b, 0, 2); check(arr[2].b, 0, 3);

    // Assignment and comparison
    u.a = 3; u.b = 7; v = u;
    check(v.a, 3, 4); check(v.b, 7, 5); check(u == v, 1, 6);
    v.b++; check(u != v, 1, 7); check(u.b, 7, 8);

    // Patterns
    v = '{a: 5, b: 6}; check({v.a, v.b}, {8'd5, 32'd6}, 9);
    v = '{1, 2}; check({v.a, v.b}, {8'd1, 32'd2}, 10);
    n = '{x: '{1, 2}, y: 3}; check({n.x.a, n.x.b[7:0], n.y[7:0]}, 24'h010203, 11);
    n.x = u; n.x.b++; check(n.x.b, 8, 12); check(u.b, 7, 13);
    n = '{default: 1}; check({n.x.a, n.x.b[7:0], n.y[7:0]}, 24'h010101, 14);
    u.b = 'x; check(u.b, 0, 15);

    // Arrays of structures
    arr[1] = v; i = 2; arr[i].b = 9; arr[i].a <= 4;
    #1 check(arr[1].b, 2, 16); check(arr[2].b, 9, 17); check(arr[2].a, 4, 18);
    arr = '{default: '{8, 9}}; check(arr[0].a, 8, 19); check(arr[2].b, 9, 20);

    // Functions
    n = change(n, 42); check(n.x.b, 42, 21); check(n.y, 2, 22);

    // Ports and members which are arrays
    p = make(8'h35);
    #1 check(q.a, 8'h35, 23); check(q.b, 5, 24);
    check({q.v[0], q.v[1], q.v[2]}, 3'b101, 25); check(r.a, 8'h36, 26);
    p.v = '{default: 1}; #1 check(r.v[1], 1, 27);
    p.v[1] = 0; #1 check(r.v[1], 0, 28); check(p.v == r.v, 1, 29);
    check($bits(p), 15, 30);

    v = i == 2 ? arr[0] : '{0, 0}; check(v.b, 9, 31);

    // Local variables
    begin
      automatic u_t l [2], m = '{6, 7};
      check(l[0].b, 0, 32); check(l[1].a, 8'hxx, 33);
      l[1] = m; l[1].b++;
      check(m.b, 7, 34); check(l[1].b, 8, 35); check(l[1].a, 6, 36);
    end

    if (fails == 0) $display("PASSED");
  end
endmodule
