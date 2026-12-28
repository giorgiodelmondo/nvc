// Real numbers in arrays and structures
`timescale 1ns/1ns
module real16_leaf(input real a[3], input real s, output real y[2], output shortreal z);
  assign y[0] = a[0] + a[1]; assign y[1] = a[2] * s; always_comb z = a[2];
endmodule
module real16;
  real a[4]; real m[2][3] = '{'{1.0, 2.0, 3.0}, '{4.5, 5.5, 6.5}};
    shortreal q[2] = '{0.1, 0.2}; real d[2] = '{default: 7.25};
  typedef struct { real r; int n; shortreal f; logic [3:0] l; real v[2]; } st_t;
  typedef struct { real x, y; } pt_t;
  st_t st = '{1.5, 3, 0.1, 4'bx1, '{8.5, 9.5}}, su;
    pt_t pt[2], po = '{x: 1.25, y: -2.0};
  real y[2]; shortreal z; real src[3];
  real16_leaf u(.a(src), .s(m[1][2]), .y(y), .z(z));
  function automatic real sum(real v[4]); real t; t = 0;
    foreach (v[i]) t += v[i]; return t; endfunction
  function automatic pt_t swap(pt_t p); pt_t r; r.x = p.y; r.y = p.x;
    return r; endfunction
  function automatic void fill(output real v[4], input real k);
    for (int i = 0; i < 4; i++) v[i] = k * i; endfunction
  function automatic void inc(ref real r); r += 0.5; endfunction
  real w; assign w = a[2] + po.x; int n = 0; always @(a[3]) n++; int ix;
  parameter real P[3] = '{1.5, 2.5, 3.5}; localparam pt_t LP = '{3.0, 4.0};
  initial begin
    $display("%f %f %f %f", a[0], m[1][0], m[0][2], d[1]);
      $display("%g %g %g", q[0], q[1], q[0] * 3);
    $display("%g %0d %g %b %g %g", st.r, st.n, st.f, st.l, st.v[0], st.v[1]);
      $display("%g %g %g", pt[0].x, po.x, po.y);
    a[1] = 2.5; a[2] <= 3.25; a[3] = 1;
      #1 $display("%g %g %g %g w=%g n=%0d", a[0], a[1], a[2], a[3], w, n);
    a[1] += 1; a[1]++; $display("%g %g", a[1], a[1] * 2 > 8.0 ? a[1] : a[2]);
    $display("sum %g", sum(a)); po = swap(po); $display("%g %g", po.x, po.y);
      fill(a, 1.5); $display("%g %g %g", a[1], a[2], a[3]);
    pt[1] = po; pt[0].y = pt[1].x + 1;
      $display("%g %g %g", pt[1].x, pt[1].y, pt[0].y);
      if (pt[1] == po) $display("eq"); if (pt[1] != pt[0]) $display("ne");
    src = '{1.0, 2.0, 0.1}; #1 $display("%g %g %g", y[0], y[1], z);
      src[0] = 10; #1 $display("%g", y[0]);
    su = st; su.v[1] = -1; su.f = 0.3;
      $display("%g %g %0.10f %g", su.v[1], su.r, su.f, st.v[1]); ix = 1;
      $display("%g %g %g", P[2], P[ix], LP.y);
    inc(a[2]); inc(po.x); $display("%g %g", a[2], po.x); ix = 9;
      $display("%g", a[ix]); a[ix] = 5; a = '{4{2.5}}; $display("%g", sum(a));
      d = m[0][0:1]; $display("%g %g", d[0], d[1]);
    m[0] = m[1];
      $display("%g %g", m[0][1], $bitstoreal($realtobits(m[0][2])));
      $display("%0d %0d", int'(m[0][2]), $rtoi(m[0][2]));
      if (m[0][2]) $display("t");
    a[0] = 5; a[1] = a[0] / 2 - 1;
      $display("%s|%0.2f|%e|%0d", $sformatf("%4.1f", a[1]), a[1], a[1], a[0]);
      case (a[0]) 5.0: $display("case"); default: $display("def"); endcase
    #3 force a[0] = 9.5; #1 $display("%g", a[0]); release a[0]; 
    begin automatic real l[3] = '{1.0,2.0,3.0}; real k[2];
      automatic pt_t lp = '{0.5, 0.25}; l[1] = l[0] + l[2]; k[1] = l[1];
      $display("%g %g %g %g", l[1], k[1], k[0], lp.y); a[0:2] = l;
      end $display("%g %g", a[1], a[2]);
  end
endmodule
