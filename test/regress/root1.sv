// Names which start in the root scope: see 1800-2023 section 23.3.1
module mon;
   int n = 0;
   always @(posedge $root.root1.clk) n++;
   always @(negedge $root.root1.u.q) $display("%0t %0d", $time, $root.root1.n);
   final $display("%0d", n);
endmodule

module sub (input clk, output reg q);
   initial q = 1;
   always @(posedge clk) q <= ~q;
endmodule

module root1;
   reg clk = 0;
   wire q;
   int n = 7;
   sub u (clk, q);
   mon m ();
   initial begin
      repeat (6) #5 clk = ~clk;
      $root.root1.n = 9;
      #1 $display("%0d %b", $root.root1.n, $root . root1.u.q);
   end
endmodule
