// The argument of $finish selects what is printed and is not the exit
// status
module vfinish1;
   initial begin
      #1 $display("PASSED");
      $finish(2);
   end
endmodule
