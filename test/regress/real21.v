// Unary operators of integers assigned to real variables
module real21; real r; integer i; reg signed [7:0] a; reg [7:0] u; real
   m[0:1]; parameter real P=-3; parameter real Q=~4;
function real f(input real x); f=-1; endfunction task t(input real x, input
   real e); if (x!=e) $display("FAILED t %f %f",x,e); endtask
initial begin i=7;a=5;u=3; r=-1; if(r!=-1.0) $display("FAILED 1 %f",r); r=-i;
   if(r!=-7.0) $display("FAILED 2 %f",r); r=-a; if (r!=-5.0)
   $display("FAILED 3"); r=~i; if (r!=-8.0) $display("FAILED 4"); r=-u; if
   (r!=253.0) $display("FAILED 5 %f",r); r=!i; if (r!=0.0)
   $display("FAILED 6"); r=!0; if (r!=1.0) $display("FAILED 6b"); r=+i; if
   (r!=7) $display("FAILED 7"); r=&u; if (r!=0) $display("FAILED 8"); r=i-10;
   if (r!=-3.0) $display("FAILED 9"); r=i/2; if (r!=3) $display("FAILED 10");
   r=i*-1; if (r!=-7) $display("FAILED 11"); r=(-1); if (r!=-1.0)
   $display("FAILED 12"); r=1?-1:2; if (r!=-1) $display("FAILED 13 %f",r);
 if (P!=-3.0) $display("FAILED 14"); if (Q!=-5.0) $display("FAILED 15");
    t(-1,-1.0); if (f(0)!=-1.0) $display("FAILED 16"); m[1]=-2; if
    (m[1]!=-2.0) $display("FAILED 17"); r<=-9; #1 if (r!=-9.0)
    $display("FAILED 18"); if (-1!=-1.0) $display("FAILED 19"); r=-i+0.5; if
    (r!=-6.5) $display("FAILED 20"); r=i<<1; if (r!=14.0)
    $display("FAILED 21"); r=-i*2.0; if (r!=-14.0) $display("FAILED 22");
    r=-(i+1); if (r!=-8.0) $display("FAILED 23"); r=i>3; if (r!=1.0)
    $display("FAILED 24"); r=a>>>1; if(r!=2) $display("FAILED 25");
    r={4'd1,4'd2}; if (r!=18) $display("FAILED 26"); r=$signed(4'hf); if
    (r!=-1.0) $display("FAILED 27"); $display("PASSED"); end endmodule
