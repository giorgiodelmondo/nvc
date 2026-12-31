// $writememh and $writememb of dynamic and associative arrays
module writemem1;
  logic [11:0] aa [int unsigned], back [0:9], dyn [];
  byte q [$];
  logic [7:0] n = 8'd4;
  task check(input string what, input [11:0] a, b);
    if (a !== b) $display("FAILED: %s %h %h", what, a, b);
  endtask
  initial begin
    aa[100] = 12'habc; aa[101] = 12'h00x; aa[103] = 12'h123;
    $writememh("writemem1.txt", aa, 100, 103);
    $readmemh("writemem1.txt", back, 2, 5);
    check("assoc 100", back[2], 12'habc); check("assoc 101", back[3], 12'h00x);
    check("assoc 102", back[4], 12'hxxx); check("assoc 103", back[5], 12'h123);
    $writememb("writemem1.txt", aa, 103, 100);
    $readmemb("writemem1.txt", back, 0, 3);
    check("down 103", back[0], 12'h123); check("down 100", back[3], 12'habc);
    dyn = '{1, 2, 3, 4};
    $writememh("writemem1.txt", dyn);
    $readmemh("writemem1.txt", back, 0, 3);
    for (int i = 0; i < 4; i++) check("dynamic", back[i], i + 1);
    $writememh("writemem1.txt", dyn, 2);
    $readmemh("writemem1.txt", back, 6, 7);
    check("from 2", back[6], 3); check("from 3", back[7], 4);
    q = '{8'h7f, 8'h80};
    $writememh("writemem1.txt", q);
    $readmemh("writemem1.txt", back, 0, 1);
    check("queue", back[0], 12'h07f); check("queue", back[1], 12'h080);
    q = {};
    $writememh("writemem1.txt", q);
    // The bounds are not extended to 64 bits
    dyn[1] = 12'h055;
    $writememh("writemem1.txt", dyn, n - 8'd3, (n + 8'd253));
    $display("PASSED");
  end
endmodule
