// The %p format specifier with handles, queries of strings and restricted
// type parameters
interface ifc;
  int a;
endinterface

typedef enum bit [2:0] { A0, B0 } e_t;
typedef struct packed { logic [3:0] a; } s_t;
typedef union packed { logic [4:0] a; logic [4:0] b; } u_t;

module sub #(parameter type enum T = e_t, type struct S = s_t);
  T x;
  S y;
endmodule

module sub2 #(parameter type union T);
  T x;
endmodule

module objfmt1;
  class C;
    int    v = 5;
    string s = "abcd";
    function int count();
      if (this.v++ != 5)
        return 0;
      return this.v-- + this.v;
    endfunction
  endclass

  typedef enum logic [8:0] { A1, B1 } e2_t;

  C c, n;
  C arr[2];
  struct { int a; C c; } st;
  process p;
  virtual ifc vi;
  ifc i0();
  string str, sq[$];
  int failed = 0;

  sub u1();
  sub #(.T(e2_t)) u2();
  sub2 #(.T(u_t)) u3();

  task check(string got, string want);
    if (got != want) begin
      $display("FAILED: '%s' instead of '%s'", got, want);
      failed = 1;
    end
  endtask

  initial begin
    c = new;
    check($sformatf("%p %p", c, n), "C null");
    arr[1] = c;
    check($sformatf("%p", arr), "'{null,C}");
    st.c = c;
    check($sformatf("%p", st), "'{a:0,c:C}");
    check($sformatf("%p", p), "null");
    p = process::self();
    check($sformatf("%p", p), "process");
    check($sformatf("%p", vi), "null");
    vi = i0;
    check($sformatf("%p", vi), "virtual interface");

    str = "hello";
    sq.push_back("xyz");
    check($sformatf("%0d %0d %0d", $size(str), $left(str), $right(str)),
          "5 0 4");
    check($sformatf("%0d %0d %0d", $low(str), $high(str), $increment(str)),
          "0 4 -1");
    check($sformatf("%0d %0d", $size(c.s), $size(sq[0])), "4 3");
    check($sformatf("%0d %0d", $dimensions(str),
                    $unpacked_dimensions(str)), "1 0");
    check($sformatf("%0d %0d", $dimensions(sq), $unpacked_dimensions(sq)),
          "2 1");

    check($sformatf("%0d %0d %0d %0d", $bits(u1.x), $bits(u2.x), $bits(u1.y),
                    $bits(u3.x)), "3 9 4 5");

    check($sformatf("%0d %0d", c.count(), c.v), "11 5");

    if (!failed) $display("PASSED");
  end
endmodule
