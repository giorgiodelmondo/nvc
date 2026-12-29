// Conversions between real numbers and integers
module real20; real r; integer i; time t; reg [7:0] b; realtime rt; parameter
   real P=2.5;
initial begin i=2.5; if(i!=3) $display("FAILED 1"); i=-2.5; if (i!=-3)
   $display("FAILED 2 %0d",i); i=$rtoi(-2.9); if(i!=-2) $display("FAILED 3");
   r=5/2; if (r!=2.0) $display("FAILED 4"); r=5/2.0; if (r!=P)
   $display("FAILED 5"); b=300.4; if (b!=44) $display("FAILED 6 %0d",b); if
   (!(1.0<2)||(2.0<=1)||!r) $display("FAILED 7"); r=2.0**0.5; if
   (r<1.41421||r>1.41422) $display("FAILED 8"); r=-r; if (r>0)
   $display("FAILED 9"); if ($ln(1.0)!=0.0||$exp(0)!=1.0||$sqrt(16)!=4.0)
   $display("FAILED 10"); r=1e3; if (r!=1000) $display("FAILED 11"); r=8'hff;
   if (r!=255.0) $display("FAILED 12"); r=-8'sd1; if (r!=-1.0)
   $display("FAILED 13"); if ($bitstoreal($realtobits(P))!=P)
   $display("FAILED 14"); r=1'b1 ?1:2.5; if (r!=1.0) $display("FAILED 15");
   $display("PASSED"); end endmodule
