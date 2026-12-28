// The type of a genvar in an expression
module genvar1;
  int total = 0;
  for (genvar i = 1; i < 4; i++) begin : g
    initial begin
      #i total += i;
    end
  end
  initial begin
    #5;
    if (total !== 6) $fatal(1, "%0d", total);
    $display("PASSED");
  end
endmodule
