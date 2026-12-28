// Triggers which are shared, waited for later or only used as a part of
// another trigger
module child(input clk, input [1:0] a);
   always @(posedge clk) $display("%0t child clk", $time);
   always @(a) $display("%0t child a=%b", $time, a);
endmodule

module trigger1;
   reg clk = 0, en = 0, rst = 1;
   reg [1:0] a = 0, b = 0, c = 0, d = 0;
   integer n_ab = 0, n_iff = 0, n_kill = 0, n_loop = 0;
   event ev;
   string waits = "";   // The order of wakeups in a time step is not defined

   // The body can suspend so this waits for the first time after all
   // procedures have started: runs before the one in the child instance
   always @(posedge clk) begin
      $display("%0t parent clk", $time);
      #1 $display("%0t parent clk + 1", $time);
   end

   always @(a) begin
      $display("%0t parent a=%b", $time, a);
      #0 ;
   end

   child u(clk, a);

   // The trigger for (a or b) is part of this trigger
   always @(a or b or c or d) $display("%0t any %b %b %b %b", $time, a, b, c, d);

   reg [2:0] sum;
   always @* sum = a + b + (c & d);
   always @(sum) $display("%0t sum=%0d", $time, sum);

   // First used as the trigger of a procedure a long time after the start
   initial begin
      #20;
      repeat (3) begin
         @(a or b);
         n_ab = n_ab + 1;
         waits = $sformatf("%s %0t:ab", waits, $time);
      end
      @(c) waits = $sformatf("%s %0t:c", waits, $time);
      // The event happened before this wait
      #1 d = 3;
      @(d) waits = $sformatf("%s %0t:d", waits, $time);
   end

   // Number of times that a trigger with a condition has fired
   initial begin
      #20;
      forever begin
         @(posedge clk iff en or negedge rst);
         n_iff = n_iff + 1;
      end
   end

   // Process terminated while it waits
   initial begin
      #20;
      fork
         begin : waiter
            forever @(posedge clk) n_kill = n_kill + 1;
         end
      join_none
      #25 disable fork;
      // Same trigger again
      @(posedge clk) $display("%0t clk after disable", $time);
   end

   initial begin
      #20;
      while (n_loop < 4) @(posedge clk or negedge clk) n_loop = n_loop + 1;
      $display("%0t loop done", $time);
   end

   // An event without a waiting process is lost
   initial begin
      -> ev;
      #22 -> ev;
      #1 -> ev;
   end
   initial #22 @(ev) $display("%0t ev", $time);

   initial begin
      #10 clk = 1; #10 clk = 0;
      a = 1; a = 2; a = 0;           // No change visible at the end
      #1 b = 1;
      #1 a = 1; b = 2;
      #3 c = 1;
      #1 a = 3;
      #1 c = 2;
      #3 clk = 1; en = 1;
      #5 clk = 0;
      #5 clk = 1; rst = 0;
      #5 clk = 0; d = 1;
      #5 force clk = 1;
      #5 release clk;
      #5 clk = 0;
      #5 clk = 1;
      #5 $display("%0d %0d %0d %0d%s", n_ab, n_iff, n_kill, n_loop, waits);
      $finish;
   end
endmodule
