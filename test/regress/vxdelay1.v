// A delay with an unknown value counts as zero
module vxdelay1;
  time    d;                  // Never assigned so X
  integer z = 32'bz;
  reg     a = 0;
  wire    b, c;
  time    t0;

  assign #(d) b = a;
  assign #z c = a;

  initial begin
    #5 a = 1;
    #1 if (b !== 1'b1 || c !== 1'b1) $display("FAILED %b %b", b, c);
    t0 = $time;
    #(d);
    if ($time != t0) $display("FAILED time %0d", $time);
    #z;
    if ($time != t0) $display("FAILED time %0d", $time);
    $display("PASSED");
  end
endmodule
