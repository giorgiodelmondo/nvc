// Tasks, functions and variables of other instances
module lf(input i); reg [3:0] v; task st(input [3:0] x); v=x; endtask
   function [3:0] gt(input z); gt=v+z; endfunction initial v=1; endmodule
module md; lf l(1'b0); initial #3 l.v=4; initial #1 if (vhier2.k!==9)
   $display("FAILED up"); endmodule
module vhier2; reg [3:0] k; md m(); initial begin k=9; #2 m.l.st(7); if
   (m.l.v!==7||m.l.gt(1)!==8) $display("FAILED 1"); #2 if (vhier2.m.l.v!==4)
   $display("FAILED 2"); force m.l.v=2; #1 if (m.l.v!==2)
   $display("FAILED 3"); m.l.v[3]=1; release m.l.v; m.l.v[3]=1; if
   (m.l.v!==4'ha) $display("FAILED 4 %h",m.l.v); $display("PASSED"); end
   endmodule
