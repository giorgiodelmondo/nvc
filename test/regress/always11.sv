// always_comb with functions, latches and iff
module always11; logic [3:0] a,b,y,z,q; logic en,clk; int n=0; function logic
   [3:0] f(input logic [3:0] i); return i+b; endfunction
always_comb begin y=f(a); n++; end always_latch if (en) z<=a; always_ff
   @(posedge clk iff en) q<=a; wire logic [3:0] w = a & b; var logic [3:0]
   vv; assign vv = a|b; int e; always @(posedge clk, negedge en) e++;
initial begin a=1;b=2;en=0;clk=0; #1 if (y!==3||z!==4'bx||w!==0||vv!==3)
   $display("FAILED 1"); b=5; #1 if (y!==6)
   $display("FAILED 2 function dep"); en=1;#1 if (z!==1)
   $display("FAILED 3"); en=0;a=7;#1 if(z!==1) $display("FAILED 4"); clk=1;#1
   if (q!==4'bx) $display("FAILED 5"); clk=0;en=1;#1 clk=1;#1 if(q!==7)
   $display("FAILED 6"); if (e<3) $display("FAILED 7 %0d",e);
   $display("PASSED"); end endmodule
