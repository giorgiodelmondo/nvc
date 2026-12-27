// Interfaces with type parameters and names of enumeration literals
interface ti #(parameter type T = logic [2:0], parameter type U = int);
  typedef struct packed { logic [3:0] hi; T lo; } s_t;
  T t;
  U u;
  s_t s;
  T m[4];
  string str;
  enum {A, B, C} e;
  function T inv(T x);
    return ~x;
  endfunction
  modport src(output t, u, s, import inv);
  modport dst(input t, u, s);
endinterface

interface ei #(parameter W = 4);
  enum logic [7:0] {A = W, B, C = W * 2} e;
endinterface

module source(ti.src p);
  initial begin
    p.t = p.inv('0);
    p.u = '1;
    p.s.lo = '1;
    p.s.hi = 4'h5;
  end
endmodule

module sink #(parameter N = 0) (ti.dst p);
  logic [$bits(p.t)-1:0] w;
  assign w = p.t;
  initial #(N) $display("sink %0d: %0d %h %h %0d %h %0d", N, $bits(w), w, p.t,
                        $bits(p.t), p.s, p.u);
endmodule

module intf7;
  ti #(.T(logic [8:0]), .U(shortint)) a();
  ti d();
  ti #(.T(logic signed [11:0])) v[2]();
  ei #(7) x();
  ei y();

  source p1(a), p2(.p(d));
  source p3[2](v);
  sink #(1) c1(a);
  sink #(2) c2(d);
  sink #(3) c3(v[1]);

  logic [$bits(v[1].t)-1:0] vt;
  logic [7:0] q[x.B:0];

  initial begin
    a.str = "hey";
    for (int i = 0; i < 4; i++) begin
      a.m[i] = i * 100;
      d.m[i] = i * 100;
    end
    v[1].m[2] = -5;
    a.e = a.B;
    x.e = x.B;
    y.e = y.C;
    #4;
    $display("%0d %0d %0d %0d", a.m[3], d.m[3], v[1].m[2], v[1].m[2] < 0);
    $display("%s %0d %0d", a.str, a.str.len(), $size(a.m));
    $display("%0d %b %h %h", a.e, a.t > 9'h100, {a.t, d.t}, a.s.lo[3:1]);
    $display("%0d %0d %0d %0d %s", x.e, y.e, x.C, x.A, x.e.name());
    $display("%0d %0d", $bits(vt), $size(q));
    foreach (a.m[i])
      $display("%0d", a.m[i]);
  end
endmodule
