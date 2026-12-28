// Variables declared in packages, see IEEE 1800-2023 section 26.2
`timescale 1ns/1ns

package vpkg3_p;
  int cnt = 5;
  logic [7:0] arr[4];
  // Initial values that need other variables declared later
  int after = cnt + 1;
  int late = later() + 1;
  int base = 21;
  function int later();
    return base * 2;
  endfunction
  function void bump();
    cnt++;
  endfunction

  event ev;
  string s = "hello";
  real r = 1.5;
  typedef struct { int a; logic [7:0] b[2]; } st_t;
  st_t st = '{3, '{8'h11, 8'h22}};
  time tm = 7;
  logic [99:0] wide = '1;
  int dyn[] = new[2];
  mailbox #(int) mb = new();

  function int next();
    static int n = 10;
    n++;
    return n;
  endfunction

  function int keep(int inc);
    int k;
    if (inc == 0) k = 100;
    else k = k + inc;
    return k;
  endfunction

  task automatic waitev(output int x);
    @(ev);
    x = cnt;
  endtask

  task automatic add(int n, ref int r);
    #1 r = r + n;
  endtask

  // Assigned while another variable is initialised
  int hits = 2;
  int first = hit();
  function int hit();
    hits++;
    return hits;
  endfunction
endpackage

package vpkg3_q;
  import vpkg3_p::*;
  int z = vpkg3_p::cnt + base;
  function int getz();
    return z + cnt;
  endfunction
endpackage

interface vpkg3_if;
  import vpkg3_p::cnt;
  int seen;
  always_comb seen = cnt;
endinterface

module sub (input int i, output int o);
  import vpkg3_p::*;
  initial #1 bump();
  always_comb o = i + cnt;
endmodule

module drv (output logic [3:0] y);
  assign y = 4'd9;
endmodule

package vpkg3_d;
  logic [3:0] a, b;
endpackage

module vpkg3;
  import vpkg3_p::*;

  int o1, o2, x, changes = 0;
  int m = vpkg3_q::z;
  logic [31:0] y;
  wire [7:0] w = arr[2];
  int own = 1;
  int own2 = increment();

  function int increment();
    own = own + 1;
    return own;
  endfunction

  sub s1 (cnt, o1);
  sub s2 (vpkg3_p::cnt, o2);
  drv d1 (.y(vpkg3_d::a));
  assign vpkg3_d::b = vpkg3_d::a + 4'd1;
  vpkg3_if i1 ();

  always_comb y = cnt * 2;
  always @(vpkg3_p::cnt) changes++;

  initial waitev(x);

  initial begin
    if (cnt !== 5 || after !== 6 || late !== 43 || base !== 21
        || vpkg3_q::z !== 26 || m !== 26)
      $fatal(1, "%0d %0d %0d %0d %0d %0d", cnt, after, late, base,
             vpkg3_q::z, m);
    if (s != "hello" || r != 1.5 || tm !== 7 || wide !== '1)
      $fatal(1, "%s %f %0d %h", s, r, tm, wide);
    if (st.a !== 3 || st.b[0] !== 8'h11 || vpkg3_p::st.b[1] !== 8'h22)
      $fatal(1, "structure");
    if (hits !== 3 || first !== 3) $fatal(1, "%0d %0d", hits, first);
    if (own !== 2 || own2 !== 2) $fatal(1, "%0d %0d", own, own2);
    if (dyn.size() != 2 || arr[0] !== 8'hxx) $fatal(1, "default");

    arr[2] = 8'h5a;
    #2;
    if (cnt !== 7 || o1 !== 14 || o2 !== 14 || y !== 14 || w !== 8'h5a)
      $fatal(1, "%0d %0d %0d %0d %h", cnt, o1, o2, y, w);
    if (changes !== 2 && changes !== 1) $fatal(1, "changes %0d", changes);
    if (vpkg3_d::a !== 9 || vpkg3_d::b !== 10 || i1.seen !== 7)
      $fatal(1, "drivers");

    cnt <= 100;
    vpkg3_p::arr[1] <= 8'h33;
    #1;
    if (cnt !== 100 || arr[1] !== 8'h33 || vpkg3_q::getz() !== 126)
      $fatal(1, "nonblocking");

    -> vpkg3_p::ev;
    #1;
    if (x !== 100) $fatal(1, "event %0d", x);

    // Static variables of the functions
    if (next() !== 11 || next() !== 12 || vpkg3_p::next() !== 13)
      $fatal(1, "static");
    if (keep(0) !== 100 || keep(1) !== 101 || vpkg3_p::keep(2) !== 103)
      $fatal(1, "keep");

    s = {s, "!"};
    r += 1;
    st.b[1][3:0] = 4'hf;
    if (vpkg3_p::s != "hello!" || vpkg3_p::r != 2.5
        || vpkg3_p::st.b[1] !== 8'h2f)
      $fatal(1, "assignment");

    force vpkg3_p::cnt = 9;
    cnt = 3;
    #1;
    if (cnt !== 9 || y !== 18) $fatal(1, "force %0d", cnt);
    release cnt;
    cnt = 4;

    add(3, vpkg3_p::cnt);
    if (cnt !== 7) $fatal(1, "ref %0d", cnt);

    vpkg3_p::mb.put(12);
    mb.get(x);
    if (x !== 12) $fatal(1, "mailbox");

    fork
      #5 cnt = 77;
      wait (vpkg3_p::cnt == 77) x = 1;
    join
    if (x !== 1) $fatal(1, "wait");
    $display("PASSED");
  end
endmodule
