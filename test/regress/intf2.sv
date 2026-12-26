// Arrays of interfaces, generic ports and ports connected to other ports
interface chan(input logic clk);
  logic       r, g;
  logic [7:0] d;
  modport m(input clk, g, output r, d);
  modport s(input clk, r, d, output g);
endinterface

interface plain;
  logic [3:0] n;
endinterface

module leaf(chan.m b, input int id);
  initial begin
    #id b.r = 1;
    b.d = id * 3;
  end
endmodule

module mid(chan b, input int id);
  leaf l(.*);
endmodule

module gen(interface b);
  always @(posedge b.clk) b.g <= b.r;
endmodule

module nonansi(x, y, z);
  plain  x;
  chan.m z;
  output y;
  assign y = x.n[2] & z.g;
endmodule

module arr(chan b [0:3], output logic [3:0] rr);
  genvar i;
  generate
    for (i = 0; i < 4; i++) begin : g
      assign rr[i] = b[i].r;
    end
  endgenerate
endmodule

module two(chan.m b[1:0]);
  initial begin
    #6 b[1].d = 8'h11;
    b[0].d = 8'h22;
  end
endmodule

module intf2;
  logic       clk = 0;
  logic [3:0] rr;
  wire        y;

  chan  b[4](clk);
  chan  c[3:0](clk);
  chan  e(clk);
  plain p();

  mid mb[4](.b(b), .id(5));
  arr a1(.b(b), .rr);
  gen g0(b[2]), g1(.b(e.s));
  nonansi n1(p, y, e);
  two tt[1:0](.b(c));

  for (genvar i = 0; i < 4; i++) begin : gg
    wire q;
    mid mm(.b(c[i]), .id(i + 1));
    assign q = c[i].r;
  end

  initial begin
    p.n = 4'b0100;
    e.r = 1;
    #7 $display("%b %h %h", rr, b[0].d, b[3].d);
    $display("%h %h %h %h", c[3].d, c[2].d, c[1].d, c[0].d);
    clk = 1;
    #1 $display("%b %b %b %b", b[2].g, e.g, y, gg[3].q);
    $display("%h %h", gg[3].mm.b.d, intf2.p.n);
  end
endmodule
