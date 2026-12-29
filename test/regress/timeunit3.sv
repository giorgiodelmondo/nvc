// Time literals and $timeformat
`timescale 1ns/1ps
module timeunit3; timeunit 1ns; timeprecision 1ps; time t; realtime r;
   initial begin #1.5ns; if ($realtime!=1.5)
   $display("FAILED 1 %f",$realtime); #500ps if ($time!=2)
   $display("FAILED 2"); #0.001; r=2us; if (r!=2000.0)
   $display("FAILED 3 %f",r); t=1.6ns; if (t!=2) $display("FAILED 4");
   $timeformat(-12,1," ps",10); if ($sformatf("%t",1.5)!=" 1500.0 ps")
   $display("FAILED 5 [%t]",1.5); $display("PASSED"); end endmodule
