// Another process calls a system task in the same time step as $finish
module vfinish1;
  reg [7:0] n = 0;

  initial begin
    #5;
    $strobe("FAILED");   // Never called
    $finish;
  end

  initial begin
    #5 n = n + 1;
    $display("PASSED");
  end

  always #5 $write("");
endmodule
