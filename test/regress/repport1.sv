// The same name more than once in the list of ports
module repjoin(a, a);
  inout [3:0] a;
  wire [3:0] a;
endmodule

module repmix(i, i, o, o);
  input [1:0] i;
  output [1:0] o;
  assign o = ~i;
endmodule

module repport1;
  reg en = 1;
  reg [3:0] r = 5;
  reg [1:0] s = 1;
  wire [3:0] b, c;
  wire [1:0] o1, o2, unused;
  bit ok = 1;
  assign b = en ? r : 4'bz;
  assign c = en ? 4'bz : r;
  repjoin u1(b, c);
  repmix u2(s, unused, o1, o2);
  initial begin
    #1 if (b !== 5 || c !== 5 || o1 !== 2 || o2 !== 2 || unused !== 1) ok = 0;
    en = 0; r = 6; s = 3;
    #1 if (b !== 6 || c !== 6 || o1 !== 0 || o2 !== 0 || unused !== 3) ok = 0;
    if (ok)
      $display("PASSED");
    else
      $display("FAILED %b %b %b %b %b", b, c, o1, o2, unused);
  end
endmodule
