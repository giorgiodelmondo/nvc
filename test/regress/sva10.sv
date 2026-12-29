// Properties with arguments, sequences and default clocking
module sva10; bit clk; logic a=0,b=0,c=0; int f1,f2,p1,c1,f3; always #5
   clk=~clk; default clocking cb @(posedge clk); endclocking
property pr(x,y,int n=1); x |-> ##n y; endproperty sequence sq; a ##1 b[*2]
   ##1 c; endsequence
A1: assert property(pr(a,b)) p1++; else f1++; C1: cover property(sq) c1++;
   A3: assert property($rose(b) |-> $past(a)) else f3++;
initial begin @(negedge clk) a=1; @(negedge clk) a=0;b=1; @(negedge clk);
   @(negedge clk) b=0;c=1; @(negedge clk) c=0; @(negedge clk) a=1; @(negedge
   clk) a=0; @(negedge clk) b=1; @(negedge clk); if (c1!=1||f1!=1||f3!=1)
   $display("FAILED c1=%0d f1=%0d f2=%0d f3=%0d",c1,f1,f2,f3); assert (a==0)
   else $display("FAILED im"); assert #0 (b); assume final (1);
   $display("PASSED"); $finish; end endmodule
