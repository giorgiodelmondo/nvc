// The wait statement waits while the condition is X or Z
module vwait1_sub (output reg f);
   initial begin
      f = 0;
      #5 f = 1;
   end
endmodule

module vwait1;
   wire f, z;
   reg h, late;
   reg [3:0] bus;
   real r;
   integer count, tf, th, tb, tr, now;

   vwait1_sub u (f);
   assign z = late ? 1'b1 : 1'bz;

   initial begin
      count = 0;
      r = 0.0;
      #3 h = 0;
      bus = 4'b00x0;
      #4 h = 1;
      bus = 4'b10x0;
      #1 r = 0.5;
      #2 late = 1;
   end

   initial begin wait (f) tf = $time; count = count + 1; end
   initial begin wait (h); th = $time; count = count + 1; end
   initial begin wait (bus) tb = $time; count = count + 1; end
   initial begin wait (r) tr = $time; count = count + 1; end
   initial begin
      wait (z);
      if ($time == 10 && count == 4 && tf == 5 && th == 7 && tb == 7 && tr == 8)
         $display("PASSED");
      else
         $display("FAILED %0d %0d %0d %0d %0d %0d", $time, count, tf, th, tb, tr);
   end
endmodule
