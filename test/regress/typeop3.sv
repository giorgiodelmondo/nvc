// Cast to the type of a variable
module typeop3; int n; initial begin n=type(n)'(4.4); if (n!=4)
   $display("FAILED "); $display("PASSED"); end endmodule
