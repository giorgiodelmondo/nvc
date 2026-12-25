// $stime returns the low 32 bits of the time in units of the module
`timescale 1ns/1ps
module stime1;
  reg [31:0] t;
  reg failed = 0;
  initial begin
    if ($stime !== 0) failed = 1;
    #1.4 if ($stime !== 1) failed = 1;
    #0.2 if ($stime !== 2) failed = 1;
    #5000000000.0 t = $stime;
    if (t !== 32'd705032706) failed = 1;
    if ($stime < 0) failed = 1;
    if (failed) $display("FAILED %0d", $stime);
    else $display("PASSED");
  end
endmodule
