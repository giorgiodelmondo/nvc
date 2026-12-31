// Variables which start at zero with --init-zero
module initzero1;
  logic [3:0] v; reg m [0:3]; wire w; logic net; integer i;
  struct packed { logic a; bit b; } s; logic [1:0] init = 2'b1x;
  assign net = w;
  function automatic logic [2:0] f(); logic [2:0] t; return t; endfunction
  logic q [$], d [];
  reg [3:0] c1, c2, c3, never; event ev; int nev = 0, runs = 0;
  always @* c1 = ~never;
  always @(never) begin runs++; c2 = never + 1; end
  always_comb c3 = ~never;
  always @(ev) nev++;
  initial begin
    automatic logic [2:0] a; static logic [1:0] b;
    d = new[1];
    if (v !== 0 || m[2] !== 0 || i !== 0 || s !== 0) $display("FAILED: module");
    if (a !== 0 || b !== 0 || f() !== 0) $display("FAILED: local");
    if (d[0] !== 0) $display("FAILED: dynamic");
    if (w !== 1'bz || init !== 2'b1x) $display("FAILED: changed");
    v = 'x;
    if (v !== 4'bx) $display("FAILED: assigned");
    #1 if (net !== 1'bx && net !== 1'bz) $display("FAILED: net");
    if (c1 !== 15 || c2 !== 1 || c3 !== 15 || runs !== 1 || nev !== 0)
      $display("FAILED: start %h %h %h %0d %0d", c1, c2, c3, runs, nev);
    -> ev; never = 4'd3;
    #1 if (c1 !== 12 || c2 !== 4 || c3 !== 12 || runs !== 2 || nev !== 1)
      $display("FAILED: later %h %h %h %0d %0d", c1, c2, c3, runs, nev);
    $display("PASSED");
  end
endmodule
