// Sampled value functions in procedures

module sva6_sub(input logic clk, input logic [7:0] d, input logic en);
  // sampled value functions in procedures
  logic [7:0] p1, p3, pg; logic r, f, st, ch; int rises = 0;
  always @(posedge clk) begin
    p1 = $past(d); p3 <= $past(d, 3); pg <= $past(d, 1, en);
    r <= $rose(d[0]); f <= $fell(d[0]); st <= $stable(d); ch <= $changed(d, @(posedge clk));
    if ($rose(d[0])) rises++;
    for (int i = 0; i < 2; i++) if ($past(d) > 200) $display("big");
    assert (p1 == $past(d)) else $display("bad");
    assert ($sampled(d) == d) else $display("%0t sampled %h %h", $time, $sampled(d), d);
  end
  always_ff @(negedge clk) if ($past(d) !== d) $display("%0t neg %h %h", $time, $past(d), d);
endmodule
module sva6;
  logic clk = 0; logic [7:0] d = 0; logic en = 0;
  sva6_sub c(clk, d, en);
  logic [7:0] q = 0;
  always @(posedge clk) begin d = d + 3; end
  always @(posedge clk) q <= q + $past(d);
  initial begin
    for (int i = 0; i < 8; i++) begin
      en = i % 3 == 0;
      #5 clk = 1; #4 $display("%0t d=%h p1=%h p3=%h pg=%h r%b f%b s%b c%b rises=%0d q=%0d", $time, d, c.p1, c.p3, c.pg, c.r, c.f, c.st, c.ch, c.rises, q); #1 clk = 0;
    end
    $finish;
  end
endmodule
