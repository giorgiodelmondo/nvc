// Real numbers in arrays and structures: events, messages and waveforms
`timescale 1ns/1ns
module real17;
  typedef struct { real r; int n; real v[2]; } st_t;
  real a[3]; st_t s; st_t sa[2]; real sc = 1.0; shortreal sh[2]; real sr;
    int ix = 1; mailbox #(real) mb = new; mailbox #(st_t) ms = new; st_t s2;
  initial $monitor("mon %g %g %g %0d", a[1], s.r, sc, s.n);
  always_comb sr = a[0] + s.v[1];
  always @(s.r) $display("%0t s.r %g", $time, s.r);
  always @(posedge sc > 1.5) $display("pos");
  initial begin #1 a[1] = 2.5; #1 s.r = 0.25; s.n = 4; #1 s.v[1] = 8;
    #1 $display("sr %g", sr); a[ix+1] <= #2 7; a[0] <= 1;
    #1 $display("%g %g %g", a[2], sr, a[0]); #2 $display("%g", a[2]);
   sa[1] = s; sa[0].v[ix] = 3.5; $display("%g %g", sa[1].v[1], sa[0].v[1]);
     mb.put(a[1]); mb.get(a[0]); ms.put(s); ms.get(s2);
     $display("%g %g", a[0], s2.v[1]);
   wait (a[0] == 2.5) $display("w"); $strobe("st %g", a[0]); a[0] = 3; sc = 2;
     void'($sscanf("4.5 6", "%f %d", a[1], s.n));
     $display("%g %0d", a[1], s.n); foreach (sh[i]) sh[i] = i / 3.0;
     $display("%0.12f", sh[1]);
   s = '{default: 0}; $display("%g %g", s.r, s.v[1]); a = '{default: 1.5};
     $display("%g", a[2] ** 2); a[0] -= 0.25; a[1] *= 2;
     $display("%g %g", a[0], a[1]); $display("%h", $realtobits(a[0]));
   if (a[0] > 1 && !(a[1] < 2)) $display("log");
     $display("%0d %0d", $bits(a), $size(a)); a[0] = 7; a[1] = -a[0];
     $display("%g %0d", a[1], a[1]); #1 $finish; end
endmodule
