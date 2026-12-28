// Members of a structure with an initial value, see 1800-2023 section 7.2.2
package vstruct3_pkg;
  typedef struct {
    int         a = 5;
    logic [3:0] b;
    bit [7:0]   c = 8'ha5;
  } s_t;
endpackage

module vstruct3_sub (input vstruct3_pkg::s_t i, output vstruct3_pkg::s_t o);
  assign o = i;
endmodule

module vstruct3;
  import vstruct3_pkg::*;

  localparam W = 9;

  typedef enum { E2 = 2, E3 = 3 } enum_t;

  typedef struct {
    s_t x;
    int k = W * 2;
    s_t y;
  } nested_t;

  typedef struct {
    logic [99:0] w = 100'h9_0000_0000_0000_0000_0000_0001;
    bit          z;
    byte         arr[3] = '{1, 2, 3};
    enum_t       e = E3;
    logic        x;
  } wide_t;

  s_t      a, o;
  s_t      arr[3], arr2[2][2];
  s_t      given = '{1, 2, 3};
  nested_t n;
  wide_t   w;

  vstruct3_sub u (.i(a), .o(o));

  function automatic s_t f();
    s_t loc;
    loc.b = 1;
    return loc;
  endfunction

  task check(input s_t v, input logic [3:0] b);
    if (v.a !== 5 || v.b !== b || v.c !== 8'ha5)
      $fatal(1, "wrong value %0d %b %h", v.a, v.b, v.c);
  endtask

  initial begin
    check(a, 'x);
    check(n.x, 'x);
    check(n.y, 'x);
    if (n.k !== 18) $fatal(1, "n.k is %0d", n.k);
    if (w.w !== 100'h9_0000_0000_0000_0000_0000_0001) $fatal(1, "w.w");
    if (w.z !== 0 || w.x !== 'x || w.e !== E3) $fatal(1, "w");
    if (w.arr[0] !== 1 || w.arr[2] !== 3) $fatal(1, "w.arr");
    foreach (arr[i]) check(arr[i], 'x);
    check(arr2[1][0], 'x);
    if (given.a !== 1 || given.b !== 2 || given.c !== 3) $fatal(1, "given");
    check(f(), 1);
    #1 check(o, 'x);
    a.b = 7;
    #1 check(o, 7);

    // A static array is initialised once and an automatic one each time
    for (int k = 0; k < 2; k++) begin
      s_t           st[7];
      automatic s_t au[5];
      foreach (st[i]) check(st[i], k == 0 ? 4'bx : 4'(i));
      foreach (au[i]) check(au[i], 'x);
      foreach (st[i]) st[i].b = i;
      foreach (au[i]) au[i].b = i;
    end

    $display("PASSED");
  end
endmodule
