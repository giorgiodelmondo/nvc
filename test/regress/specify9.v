// The delays of module paths are not used with --no-specify
module specify9_sub (input a, clk, output y, output reg q);
   assign #2 y = a;
   always @(posedge clk) q <= a;
   specify
      (a => y) = 5;
      (posedge clk => (q +: a)) = 7;
      $setup(a, posedge clk, 3);
   endspecify
endmodule

module specify9;
   reg a = 0, clk = 0;
   wire y, q;
   specify9_sub u (a, clk, y, q);
   initial begin
      #10 a = 1;
      #1 clk = 1;
      #1 #0 if (y === 1 && q === 1) $display("PASSED");
      else $display("FAILED y %b", y);
   end
endmodule
