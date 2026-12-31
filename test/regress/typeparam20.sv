// Methods of an enumeration which is the value of a type parameter
package typeparam20_pkg;
  typedef enum logic [3:0] { A = 4'h1, B = 4'h2, C = 4'h4, LAST = 4'h8 } one_t;
  typedef enum logic [2:0] { X = 3'd3, YY = 3'd5 } two_t;
endpackage

module sub #(parameter int W = 4, parameter type T = logic [W-1:0])
   (input T s, output logic undef, output T following);
  function automatic logic is_undefined(T sig);
    logic is_defined = 1'b0;
    for (int i = 0, T t = t.first(); i < t.num(); i += 1, t = t.next())
      is_defined |= (sig === t);
    return ~is_defined;
  endfunction

  assign undef = is_undefined(s);
  assign following = s.next();

  T v;
  string str;
  int n;

  initial begin
    v = v.last();
    n = v.num();
    v = v.prev();
    str = v.name();
  end
endmodule

module typeparam20;
  import typeparam20_pkg::*;
  one_t a = A, an;
  two_t b = X, bn;
  logic au, bu;

  sub #(4, one_t) u1(a, au, an);
  sub #(.T(two_t), .W(3)) u2(b, bu, bn);

  initial begin
    #1;
    if (au !== 0 || bu !== 0 || an !== B || bn !== YY) $fatal(1, "first");
    if (u1.n != 4 || u1.v !== C || u1.str != "C") $fatal(1, "one");
    if (u2.n != 2 || u2.v !== X || u2.str != "X") $fatal(1, "two");
    a = one_t'(4'h6);
    b = two_t'(3'd0);
    #1;
    if (au !== 1 || bu !== 1) $fatal(1, "undefined");
    a = LAST;
    b = YY;
    #1;
    if (au !== 0 || bu !== 0 || an !== A || bn !== X) $fatal(1, "wrap");
    $display("PASSED");
  end
endmodule
