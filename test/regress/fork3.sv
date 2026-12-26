// Forks inside other forks
module fork3;
   initial begin : p
      fork : f1
         int v;
         begin
            v=1;
            #1 $display("v %0d",v);
         end
         begin
            #0 v=7;
         end
      join
      fork
         begin
            fork
               #3 $display("gc %0t",$time);
            join_none
         end
      join
      wait fork;
      $display("wf %0t",$time);
      #5 fork : c1
         begin
            #4 $display("c1 no");
         end
         begin
            #1 disable c1;
            $display("dis %0t",$time);
         end
      join
      $display("end %0t",$time);
      fork
         begin
            fork
               #3 $display("gc no");
            join_none
            #1;
         end
      join_any
      disable fork;
      #5 $display("e2 %0t",$time);
   end
   initial begin
      fork
         #100 begin
            $display("late");
            $display("PASSED");
         end
      join_none
   end
endmodule
