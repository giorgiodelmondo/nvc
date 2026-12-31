// Variables which start at zero with --init-zero
module initzero1;
  logic [3:0] v; reg m [0:3]; wire w; logic net; integer i;
  struct packed { logic a; bit b; } s; logic [1:0] init = 2'b1x;
  assign net = w;
  function automatic logic [2:0] f(); logic [2:0] t; return t; endfunction
  logic q [$], d [];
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
    $display("PASSED");
  end
endmodule
