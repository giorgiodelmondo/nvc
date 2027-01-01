// Times with any number of digits
`timescale 10ns/1ps
module vtimeformat2;
  logic [199:0] v = 200'd123456789012345678901234567890;
  logic signed [99:0] n = -100'sd99999999999999999999999995;
  string s;
  int errors = 0;

  task check(string expect_s);
    if (s != expect_s) begin
      errors++;
      $display("got '%s' expected '%s'", s, expect_s);
    end
  endtask

  initial begin
    $timeformat(-12, 0, "", 0);
    $sformat(s, "%t", v); check("1234567890123456789012345678900000");
    $timeformat(-9, 2, " ns", 0);
    $sformat(s, "%0t", v); check("1234567890123456789012345678900.00 ns");
    $timeformat(-6, 2, " us", 0);
    $sformat(s, "%0t", v); check("1234567890123456789012345678.90 us");
    $sformat(s, "%0t", n); check("-999999999999999999999999.95 us");
    $sformat(s, "%0t", 16'd1); check("0.01 us");
    $sformat(s, "%0t", 20'd99999); check("999.99 us");
    $timeformat(-6, 1, "", 0);
    $sformat(s, "%0t", n); check("-1000000000000000000000000.0");
    $sformat(s, "%0t", 16'd65535); check("655.4");
    $sformat(s, "%0t", 16'd4); check("0.0");
    $sformat(s, "%0t", 16'd5); check("0.1");
    $timeformat(0, 0, " s", 0);
    $sformat(s, "%0t", 16'd1); check("0 s");
    $sformat(s, "%0t", 64'd50_000_000); check("1 s");
    $sformat(s, "%0t", 64'd49_999_999); check("0 s");
    $timeformat(-9, 1, "ns", 12);
    $sformat(s, "%t|%8t|%-8t|%0t", 2, 2, 2, 2.25);
    check("      20.0ns|  20.0ns|20.0ns  |22.5ns");
    $sformat(s, "%09t", 2); check("   20.0ns");
    $sformat(s, "%0t", 16'bx); check("xns");
    if (errors == 0) $display("PASSED");
  end
endmodule
