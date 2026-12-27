// Sizes which depend on the parameters of an interface in the same module
interface ie #(parameter W = 3, parameter V = 1);
  localparam X = W * 2;
  logic [W-1:0] d;
endinterface

module leaf #(parameter N = 1, parameter D = 0) (input logic [N-1:0] x);
  initial #(D) $display("leaf %0d: %0d %b", D, N, x);
endmodule

module mid(ie p);
  wire [7:0] n = p.d;
  logic [7:0] q = 0;
  leaf #(p.W, 11) a(p.d);
  leaf #(.N(p.W + 1), .D(12)) b({1'b1, p.d});
  if (p.W > 2) begin : g
    leaf #(p.W * 2, 13) c({p.d, p.d});
    always @(p.d) q = p.d + 1;
  end
  for (genvar i = 0; i < 2; i++) begin : f
    logic [p.W+i-1:0] v;
    assign v = n + i;
    initial #(14 + i) $display("%0d %b %b", i, v, q);
  end
endmodule

module intf8;
  ie #(5) i();
  ie #(.W(i.X)) i2();
  mid m(i);
  leaf #(i.W, 16) l(i.d);
  for (genvar k = 0; k < 2; k++) begin : f
    ie #(k + 1) j();
    logic [j.W+i.W-1:0] z;
    leaf #(j.W, 17 + k) r(j.d);
    assign z = {j.d, i.d};
    initial begin
      j.d = '1;
      #(19 + k) $display("%0d %b", $bits(z), z);
    end
  end

  // Parameter overrides
  ie a[2]();
  ie b(), c();
  ie #(.V(8)) o();
  defparam c.W = 6, a[1].W = 9;
  defparam o.W = 2;
  logic [b.W-1:0] zb;
  logic [c.W-1:0] zc;
  logic [a[0].W-1:0] z0;
  logic [a[1].W-1:0] z1;
  logic [o.W+o.V-1:0] zo;
  if (1) begin : g
    ie n();
    defparam n.W = 7;
    logic [n.W-1:0] zn;
    initial #21 $display("%0d %0d", $bits(zn), $bits(n.d));
  end

  initial begin
    i.d = 5'h15;
    #22;
    $display("%0d %0d", $bits(i2.d), i2.X);
    $display("%0d %0d %0d %0d %0d", $bits(zb), $bits(zc), $bits(z0),
             $bits(z1), $bits(zo));
    $display("%0d %0d %0d %0d %0d", $bits(b.d), $bits(c.d), $bits(a[0].d),
             $bits(a[1].d), $bits(o.d));
  end
endmodule
