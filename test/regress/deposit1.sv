// Blocking assignments which often do not change the value: the generated
// code skips these without calling the model
module deposit1;
  localparam int N = 1500;
  logic         clk = 0;
  logic [7:0]   d = 0, t = 0, q = 0, s = 0;
  logic [99:0]  w = 0, wd = 0;
  logic [199:0] big = 0;
  logic         b = 0, z = 0;
  logic [7:0]   f = 0;
  real          r = 0;
  shortreal     sr = 0;
  int           changes = 0, wchanges = 0, bchanges = 0;

  // Has no effect in most cycles, but has to run again when another
  // process has changed the temporary variable
  always @(posedge clk) begin
    t = d;
    w = wd;
    q <= t;
  end

  always @(negedge clk) begin
    if (d[1:0] == 3) t = ~d;
  end

  always @(t) changes++;
  always @(w) wchanges++;
  always @(b) bchanges++;

  // The same with many kinds of values
  function automatic void store(int i);
    b = (i / 50) & 1;
    z = (i % 200 == 199) ? 1'bz : 1'bx;
    s[3:0] = i / 100;
    s[7:4] = i / 300;
    big = {40{5'(i / 70)}};
    r = i / 90;
    sr = i / 80;
  endfunction

  initial begin
    for (int i = 0; i < N; i++) begin
      if (i % 37 == 0) d = d + 1;
      if (i % 101 == 0) wd = {wd[98:0], ~wd[99]};
      store(i);
      if (b !== 1'((i / 50) & 1)) $fatal(1, "b %0d", i);
      if (z !== ((i % 200 == 199) ? 1'bz : 1'bx)) $fatal(1, "z %0d", i);
      if (s !== {4'(i / 300), 4'(i / 100)}) $fatal(1, "s %0d", i);
      if (big !== {40{5'(i / 70)}}) $fatal(1, "big %0d", i);
      if (r != i / 90 || sr != i / 80) $fatal(1, "r %0d", i);
      #5 clk = 1;
      #1;
      if (t !== d || q !== d || w !== wd) $fatal(1, "t %0d", i);
      #4 clk = 0;
      #1;
      if (t !== (d[1:0] == 3 ? ~d : d)) $fatal(1, "neg %0d", i);
    end

    if (bchanges != N / 50 - 1) $fatal(1, "bchanges %0d", bchanges);
    if (wchanges != (N + 100) / 101) $fatal(1, "wchanges %0d", wchanges);
    $display("changes %0d", changes);

    // The variable has its forced value until the first assignment after
    // the release
    for (int i = 0; i < 400; i++) begin
      if (i == 200) force f = 8'h55;
      if (i == 300) release f;
      if (i == 300 && f !== 8'h55) $fatal(1, "released %h", f);
      set_f(i < 250 ? 8'h11 : 8'h55);
      if (f !== (i < 200 ? 8'h11 : 8'h55)) $fatal(1, "f %0d %h", i, f);
      #1;
    end
    set_f(8'h11);
    if (f !== 8'h11) $fatal(1, "f at the end");
    $display("PASSED");
  end

  function automatic void set_f(logic [7:0] v);
    f = v;
  endfunction
endmodule
