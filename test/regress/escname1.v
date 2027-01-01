// The name of a module contains characters which cannot be used in a file name
module \sub="a/b*?" (output y);
  assign y = 1'b1;
endmodule

module escname1;
  wire y;
  \sub="a/b*?" u(y);
  initial #1 if (y === 1'b1) $display("PASSED");
  else $display("FAILED");
endmodule
