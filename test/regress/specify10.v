// Conditional paths with ifnone; the style of pulses is accepted without effect
`timescale 1ns/1ns
module d(input a, input s, output y);
   buf(y,a);
   specify
      pulsestyle_onevent y; showcancelled y;
      if (s) (a=>y)=3;
      ifnone (a=>y)=5;
   endspecify
endmodule

module d2(input a, output y);
   buf(y,a);
   specify
      noshowcancelled y; pulsestyle_ondetect y;
      (a=>y)=(2,4);
   endspecify
endmodule

module specify10;
   reg a, s;
   wire y, z;
   time t;
   d u(a,s,y);
   d2 v(a,z);
   always @(y) t=$time;
   initial begin
      a=0; s=1;
      #10 a=1;
      #10 if (t!=13) $display("FAILED 1 %0d",t);
      s=0;
      #10 a=0;
      #3 if (z!==1) $display("FAILED 2");
      #1 if (z!==0) $display("FAILED 3");
      #6 if (t!=35) $display("FAILED 4 %0d",t);
      $display("PASSED");
   end
endmodule
