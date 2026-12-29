// Unary operators of integers assigned to real variables
module real20;
   real r;
   integer i;
   reg [7:0] u;

   initial begin
      i = 7; u = 3;
      r = -1;
      if (r != -1.0) $display("FAILED 1 %f", r);
      r = -i;
      if (r != -7.0) $display("FAILED 2 %f", r);
      r = ~i;
      if (r != -8.0) $display("FAILED 3 %f", r);
      r = -u;
      if (r != 253.0) $display("FAILED 4 %f", r);
      r = +i;
      if (r != 7.0) $display("FAILED 5 %f", r);
      r = -i + 0.5;
      if (r != -6.5) $display("FAILED 6 %f", r);
      $display("PASSED");
   end
endmodule
