// Delays of nets, force, release and deassign
module netdelay1; reg [3:0] a,b; reg clk; wire [3:0] w; integer n; assign
   #(2,3) w=a; reg r; wire #4 nd = r; reg e; event ev;
always @(ev or a) n=n+1; initial begin n=0;a=0;r=0;e=1; #10 a=15; #2 if
   (w!==15) $display("FAILED 1 %b",w); a=0; #2 if(w!==15)
   $display("FAILED 2"); #1 if (w!==0) $display("FAILED 3"); r=1; #2 r=0; #5
   if (nd!==0) $display("FAILED 4"); n=0; ->ev; #1 a=3; #1 if (n!=2)
   $display("FAILED 7"); a<=#3 9; a<=#1 8; #2 if (a!==8)
   $display("FAILED 8"); #2 if(a!==9) $display("FAILED 9"); force a=2; a=5;
   #1 if (a!==2) $display("FAILED 10"); release a; if (a!==2)
   $display("FAILED 11"); assign b=a; a=6; #1 if (b!==6)
   $display("FAILED 12"); deassign b; a=7; #1 if (b!==6)
   $display("FAILED 13"); force w[1]=1; #5 if (w!==4'b0111)
   $display("FAILED 14 %b",w); release w; #1 if (w!==7)
   $display("FAILED 15"); wait(a==7) n=5; if (n!=5) $display("FAILED 16");
   $display("PASSED"); end endmodule
