// Nets which keep their value when they are not driven
module cell_ (inout trireg s, input logic e, d);
  assign s = e ? d : 1'bz;
endmodule
module trireg1;
  `define CHECK(c) if (!(c)) $fatal(1, "line %0d: %b %b %b %b", `__LINE__, c, v, l, s);
  trireg c;
  trireg [39:0] v;
  trireg (large) l;
  trireg (small) s;
  wire p;
  logic d = 1, e = 0, w = 1'bz;
  logic [39:0] vd = 'z;
  assign c = e ? d : 1'bz;
  assign v = vd;
  assign (weak0, weak1) l = w;
  assign (weak0, weak1) s = w;
  cell_ u (p, e, d);
  if (1) begin : g
    trireg t;
    assign t = e ? d : 1'bz;
  end
  initial begin
    #1 `CHECK(c === 1'bx && v === 'x)
    e = 1; vd = 40'h8123456789; force l = 1; force s = 1;
    #1 `CHECK(c === 1 && v === 40'h8123456789 && g.t === 1 && p === 1)
    e = 0; vd = 'z; release l; release s;
    #1 `CHECK(c === 1 && v === 40'h8123456789 && g.t === 1 && p === 1)
    `CHECK(l === 1 && s === 1)
    w = 0;     // Stronger than the small charge only
    #1 `CHECK(l === 1 && s === 0)
    vd[3:0] = 4'h0; d = 0; e = 1;
    #1 `CHECK(v === 40'h8123456780 && c === 0)
    vd = 'z; e = 0; d = 1;
    #1 `CHECK(v === 40'h8123456780 && c === 0 && g.t === 0 && p === 0)
    e = 1; d = 1'bx;
    #1 e = 0;
    #1 `CHECK(c === 1'bx)
    $display("PASSED");
  end
endmodule
