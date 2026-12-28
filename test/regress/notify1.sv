// Notifiers of timing checks and the checks $width and $period
`timescale 1ns/1ps

primitive udp_dff (q, d, clk, notifier);
   output q; reg q;
   input d, clk, notifier;
   table
      0 (01) ? : ? : 0;
      1 (01) ? : ? : 1;
      ? (?0) ? : ? : -;
      * ?    ? : ? : -;
      ? ?    * : ? : x;
   endtable
endprimitive

module dff (input d, clk, output q);
   reg notifier;
   udp_dff (q, d, clk, notifier);
   specify
      $setup(d, posedge clk, 3, notifier);
      $hold(posedge clk, d, 2, notifier);
   endspecify
endmodule


module pulse (input clk);
   reg nw = 0, np = 0, nz = 1'bz;
   integer cw = 0, cp = 0;
   always @(nw) cw = cw + 1;
   always @(np) cp = cp + 1;
   specify
      $width(posedge clk, 4, 1, nw);
      $period(posedge clk, 10, np);
      $period(negedge clk, 10, nz);
   endspecify
endmodule

module notify1;
   reg d = 0, clk = 0, p = 0;
   wire q;
   integer fails = 0;

   dff u (d, clk, q);
   pulse w (p);

   task check(input [159:0] name, input integer got, input integer want);
      if (got !== want) begin
         $display("FAILED %0s: %0d, expected %0d", name, got, want);
         fails = fails + 1;
      end
   endtask

   initial begin
      #10 d = 1;
      #10 clk = 1;              // Good
      #5;
      check("q good", q, 1);
      check("notifier", u.notifier === 1'bx, 1);
      clk = 0;
      #10 d = 0;
      #1 clk = 1;               // Setup violation
      #1;
      check("q setup", q === 1'bx, 1);
      check("notifier setup", ^u.notifier === 1'bx, 0);
      #5 clk = 0;
      #10 clk = 1;              // Good again
      #1 check("q again", q, 0);
      #0.5 d = 1;               // Hold violation
      #1 check("q hold", q === 1'bx, 1);
      #10;
      // Width and period
      p = 1; #5 p = 0; #10;     // Good
      check("width good", w.cw, 0);
      p = 1; #2 p = 0; #3;      // Too short
      check("width short", w.cw, 1);
      check("period good", w.cp, 0);
      p = 1; #5 p = 0; #20;     // Period of 5
      check("period short", w.cp, 1);
      check("width same", w.cw, 1);
      p = 1; #0.5 p = 0; #20;   // Not reported because of the threshold
      check("width glitch", w.cw, 1);
      check("z stays", w.nz === 1'bz, 1);
      if (fails == 0) $display("PASSED");
      $finish;
   end
endmodule
