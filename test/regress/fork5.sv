// The memory used by a finished fork must be reused
module fork5;
   int n=0;
   event e;
   int k=0;
   always @(e) k++;
   initial begin
      for (int i=0;i<600000;i++) begin
         fork
            automatic int q=i;
            begin
               #1 n+=q&1;
            end
            begin
               #1 ->e;
            end
         join
      end
      if (n == 300000 && k == 600000) $display("PASSED");
      else $display("FAILED %0d %0d", n, k);
   end
endmodule
