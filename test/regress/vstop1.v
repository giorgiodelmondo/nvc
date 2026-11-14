// $stop ends a batch run like $finish
module vstop1;
  reg r = 0;
  always #1 r = ~r;

  initial begin
    #5 $display("PASSED");
    $stop;
    $display("FAILED: the process continued after $stop");
  end

  initial #6 $display("FAILED: time advanced after $stop");
endmodule
