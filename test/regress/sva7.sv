// Reports of concurrent assertions and the control tasks
module sva7_sub(input logic clk, a);
  c1: assert property (@(posedge clk) a) $display("%0t %m pass", $time);
      else $display("%0t %m fail", $time);
  c2: assert property (@(posedge clk) a |-> ##3 a) $display("%0t %m pass", $time);
      else $display("%0t %m fail", $time);
endmodule

module sva7;
  logic clk = 0, a = 1, b = 0, off = 0;
  sva7_sub x(clk, a), y(clk, a);
  // These use the default report
  r1: assert property (@(posedge clk) b);
  r2: assume property (@(posedge clk) disable iff (off) 1 |-> ##1 b);
  assert property (@(posedge clk) $rose(a) |-> a [*4]);
  r3: cover property (@(posedge clk) a ##1 !a);
  cover property (@(posedge clk) b) $display("not covered");
  initial repeat (25) #5 clk = ~clk;
  initial begin
    #7 $display("off x");
    $assertoff(0, sva7.x);
    $assertfailoff(0, r1);
    #13 off = 1;
    #7 $display("on x, off y.c1, kill y.c2");
    $asserton(0, x);
    $assertoff(0, y.c1);
    $assertkill(1, sva7.y.c2);
    #20 $display("all off");
    $assertoff;
    #20 $display("all on without pass statements");
    $asserton;
    $assertpassoff(0);
    #20 a = 0;
    $display("a is zero");
    #20 $display("without fail statements");
    $assertfailoff(0, x, y);
    $assertoff(0, nothere);
  end
endmodule
