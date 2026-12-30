// The formal arguments of a macro on several lines
`define F(A, B,
          C) A + B * C
`define G(
   X,   // first
   Y = 3
   ) \
   X - Y
`define H(P /* c
 d */, Q) P``Q

module macro11;
   initial begin
      if (`F(1, 2, 3) !== 7) $fatal(1, "F");
      if (`G(9) !== 6 || `G(9, 1) !== 8) $fatal(1, "G");
      if (`H(1, 2) !== 12) $fatal(1, "H");
      if (`__LINE__ !== 17) $fatal(1, "line %0d", `__LINE__);
      $display("PASSED");
   end
endmodule
