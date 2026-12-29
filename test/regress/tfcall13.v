// Arguments of tasks in the older form
module tfcall13; reg [3:0] c; task ta; input [3:0] x; output [3:0] y; inout
   z; reg [3:0] l; begin l=x+1; y=l; z=~z; end endtask reg [3:0] o; reg z;
   function [7:0] fn; input [3:0] a,b; reg [3:0] t; begin:x integer i; t=0;
   for(i=0;i<4;i=i+1) t[i]=a[3-i]; fn={t,b}; end endfunction
initial begin z=0; ta(3,o,z); if (o!==4||z!==1) $display("FAILED 1"); if
   (fn(4'b0010,4'h9)!==8'h49) $display("FAILED 2 %h",fn(2,9));
   ta(o,{c[0],o[2:0]},c[1]); $display("PASSED"); end endmodule
