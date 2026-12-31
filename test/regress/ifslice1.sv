// Slices of arrays of interfaces and names made with $sformatf
interface bus_if #(parameter N = 0); logic [7:0] v; modport slave(input v); modport master(output v); endinterface
module leaf #(parameter string ID = "", parameter M = 2) (bus_if.slave p [M], input [7:0] base);
  initial #2 $display("%s: %0d %0d (%0d)", ID, p[0].v, p[M-1].v, base);
endmodule
module mid (bus_if.slave q [4]);
  leaf #(.ID("mid")) l (.p(q[2:3]), .base(8'd0));
  leaf #(.ID("midpos")) m (.p(q[1+:2]), .base(8'd0));
endmodule
module ifslice1;
  bus_if a[8] ();
  bus_if d[7:0] ();
  for (genvar i = 0; i < 8; i++) begin assign a[i].v = i; assign d[i].v = i + 100; end
  for (genvar i = 0; i < 4; i++) begin : g
     leaf #(.ID($sformatf("leaf%0d-%s", i, "x"))) l (.p(a[i*2 +: 2]), .base(8'(i*2)));
     leaf #(.ID($sformatf("down%0d", i))) k (.p(d[i*2 +: 2]), .base(8'(i*2)));
  end
  leaf #(.ID("neg")) n (.p(a[7 -: 2]), .base(8'd6));
  mid mm (.q(a[4:7]));
endmodule
package own;
  localparam int A = 4;
  typedef logic [A-1:0] nib_t;
  localparam own::nib_t B = $clog2(own::A) + 3;
  function automatic own::nib_t twice(own::nib_t x); return x * 2; endfunction
  localparam own::nib_t C = own::twice(own::B);
endpackage
