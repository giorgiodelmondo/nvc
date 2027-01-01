// Names of macros which are joined from the arguments of another macro
`define S_x 1
`define PICK(a, v) \
`ifdef S_``a \
  initial v = 1; \
`else \
  initial v = 2; \
`endif
`define MAKE(a, n) `define get_``a (n)
`define DROP(a) `undef get_``a

module ppjoin1;
  int first = 0, second = 0, third = 0;
  `PICK(x, first)
  `PICK(y, second)
  `MAKE(seven, 7)
  `MAKE(eight, 8)
  `DROP(eight)
`ifdef get_eight
  initial third = 1;
`endif
  initial begin
    #1;
    if (first == 1 && second == 2 && third == 0 && `get_seven == 7)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d", first, second, third);
  end
endmodule
