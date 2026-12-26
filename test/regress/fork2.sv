// Forks in tasks, functions and always procedures
module fork2;
   int n=0;
   logic [7:0] q=0;
   logic clk=0;
   always #1 clk=~clk;
   task st(int d);
      fork
         #d $display("st a %0t",$time);
         #(d+1) $display("st b %0t",$time);
      join
      $display("st done");
   endtask

   task automatic nn(int d);
      int loc;
      loc=d*2;
      fork
         begin
            #d $display("nn %0d %0d %0t",d,loc,$time);
            loc++;
         end
         begin
            #(d+1) $display("nn2 %0d",loc);
         end
      join_none
   endtask

   function automatic void fn(int d);
      fork
         begin
            #d $display("fn %0d %0t",d,$time);
         end
      join_none
   endfunction

   always @(posedge clk) fork
      q<=q+1;
   join
   initial begin
      st(2);
      nn(3);
      nn(5);
      #10;
      fn(2);
      #5;
      $display("q %0d",q);
      begin : bb
         fork
            begin
               #5 $display("bbchild %0t",$time);
            end
         join_none
         #1 disable bb;
      end
      $display("after bb %0t",$time);
      #10;
      $display("PASSED");
      $finish;
   end
endmodule
