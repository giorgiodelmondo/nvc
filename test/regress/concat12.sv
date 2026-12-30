// The number of elements is only known when the design runs

module concat12;
   int f2[2] = '{5, 6};
   int g[3];

   initial begin
      g = {f2, 1};
      $display("%p", g);
      g = {f2, f2};   // Error
      $display("not reached");
   end
endmodule
