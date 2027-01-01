// Escaped names of macros and an include followed by a long comment
`define \start+1 3 *
`define \end! - 0
`define PLAIN 4
`undef \start+1
`define \start+1 5 +
`include "escmacro1.vh" /* this comment ends on
   another line */
module escmacro1;
  reg ok;
  initial begin
    ok = 1;
    if (`\start+1 `\PLAIN `\end! !== 9) ok = 0;
`ifndef \end!
    ok = 0;
`endif
`ifdef \none
    ok = 0;
`elsif \PLAIN
`else
    ok = 0;
`endif
    if (`FROM_HEADER !== 12) ok = 0;
    if (`__LINE__ !== 24) ok = 0;
    if (ok) $display("PASSED");
    else $display("FAILED");
  end
endmodule
