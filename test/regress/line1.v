// `__LINE__ is a decimal number
module line1;
  initial begin
    if (`__LINE__ !== 4) $display("FAILED");
    $display("%0d", `__LINE__);
    $display("PASSED");
  end
endmodule
