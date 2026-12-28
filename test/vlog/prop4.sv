module prop4(input logic clk, rst, a, b);
  default disable iff (rst);
  sequence s(x, n);
    x ##[1:n] b;
  endsequence
  p1: assert property (@(posedge clk) a |=> s(!a, 3)) else $error("p1");
  p2: cover property (@(posedge clk) disable iff (0) not $rose(b));
  p3: assert property (@(posedge clk) a until b);           // Skipped
  p4: assert property (@(posedge clk) a |-> nothere);       // Skipped
endmodule
