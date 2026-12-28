// Real numbers in arrays and structures: arguments and nested types
module real18; real a[2][3]; real one[1]; typedef real ra_t[2];
  ra_t ta, tb, tc;
  typedef struct {ra_t q; struct {shortreal s; real r;} n; string nm; } big_t;
  big_t b, c; big_t ba[2];
 logic [3:0] l; int i; real x; realtime rt[2]; wire real_w = 1; bit [63:0] rb;
 function automatic ra_t mk(real u, real v); mk[0] = u; mk[1] = v; endfunction
 function automatic real get(big_t z); return z.q[1] + z.n.r; endfunction
 task show(input ra_t p, output real o[2]); #1 $display("%g %g", p[0], p[1]);
   o[0] = p[1]; o[1] = p[0]; endtask
 task st(real v); real keep[2]; keep[1] += v; $display("k %g", keep[1]);
   endtask
 always_ff @(posedge l[0]) begin tc[0] <= ta[1]; tc[1] <= ta[0]; end
 generate for (genvar g = 0; g < 2; g++) begin : gg real loc[2] = '{0.5, 1.5};
   initial #(g+1) loc[g] = loc[1] + g; end endgenerate
 initial begin one[0] = 3.5; one = '{one[0] + 1}; $display("%g", one[0]);
   ta = '{1.5, 2.5}; tb = ta; if (ta == tb) $display("same"); tb[1] = 9;
   if (ta != tb) $display("diff");
  show(tb, ta); $display("%g %g", ta[0], ta[1]); l = 0; #1 l = 1;
    #1 $display("%g %g", tc[0], tc[1]); tb = mk(0.25, 0.75);
    $display("%g %g", tb[0], tb[1]);
  b.q = tb; b.n = '{0.1, 6.25}; b.nm = "hi"; c = b; ba[1] = c; ba[1].n.r *= 2;
    i = 1;
    $display("%g %0.9f %g %s %g", c.q[1], c.n.s, ba[i].n.r, ba[1].nm, get(ba[1]));
    st(1.5); st(2.5);
  a[1][2] = 1e300; a[1][1] = -1e-300; a[0] = a[1];
    $display("%g %g", a[0][2], a[0][1]); a[1][i] <= 5.0;
    #1 $display("%g", a[1][1]); x = a[1][1]; x++; a[1][1]--;
    $display("%g %g", x, a[1][1]); rt[1] = $realtime; $display("%g", rt[1]);
  rb = $realtobits(a[1][1]); $display("%h", rb); a[0][0] = $bitstoreal(rb);
    $display("%g", a[0][0]); $display("%g %g", gg[0].loc[0], gg[1].loc[1]);
    gg[1].loc[0] = 77.5; $display("%g", gg[1].loc[0]);
    x = 1 + a[1][1] * 2 - i / 2; $display("%g", x);
    #(a[1][1]) $display("t %0t", $time);
  l = a[1][1]; $display("%0d", l); {l, i} = 36'h500000007; a[0][0] = i;
    $display("%g", a[0][0]); fork begin automatic real q[2] = '{1.0, 2.0};
    #1 q[0] += q[1]; $display("fk %g", q[0]);
    end join $swrite(b.nm, "%f", a[0][0]); $display("%s", b.nm); a[2][0] = 5;
    $display("%g", a[2][0]); end
endmodule
