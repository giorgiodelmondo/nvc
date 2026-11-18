// Ports connected to a whole net share its signal ("collapsed"): they must
// still be visible under their own name in the instance (lvdsim issue 16)

module port_alias1_sub (input i, output reg o, output [3:0] v);
  always @(*) o = ~i;
  assign v = {4{i}};
endmodule

module port_alias1;
  reg        a = 1'b1;
  wire       b;
  wire [3:0] w;
  wire [7:0] wide;

  port_alias1_sub u (.i(a), .o(b), .v(w));
  port_alias1_sub u2 (.i(a), .o(), .v(wide[3:0]));   // part-select: not an alias
endmodule
