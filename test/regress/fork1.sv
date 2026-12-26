// All kinds of fork and join
module fork1;
   int n=0;
   task automatic t(int d, int v);
      #d n+=v;
      $display("t %0d %0t",v,$time);
   endtask

   initial begin
      fork
      join
      fork
         #5 n=n+1;
         #3 n=n+2;
      join
      $display("j %0d %0t",n,$time);
      fork
         #5 n=n+1;
         #3 n=n+2;
      join_any
      $display("ja %0d %0t",n,$time);
      wait fork;
      $display("wf %0d %0t",n,$time);
      fork
         $display("child");
      join_none
      $display("parent");
      #1;
      fork
         t(1,10);
         t(2,20);
      join
      $display("tj %0d %0t",n,$time);
      for (int i=0;i<3;i++) fork
         automatic int k=i;
         begin
            #(k+1) $display("k %0d %0t",k,$time);
         end
      join_none
      wait fork;
      $display("wf2 %0t",$time);
      for (int i=0;i<3;i++) begin
         automatic int k=i;
         fork
            begin
               #(k+1) $display("k2 %0d %0t",k,$time);
            end
         join_none
      end
      wait fork;
      $display("wf3 %0t",$time);
      for (int i=0;i<3;i++) fork
         #1 $display("i %0d",i);
      join_none
      wait fork;
      fork
         #10 $display("never");
         #1 $display("one");
      join_any
      disable fork;
      $display("df %0t",$time);
      #20 $display("z %0t",$time);
      fork : lab
         #10 $display("never2");
         begin
            #1 disable lab;
         end
      join
      $display("dl %0t",$time);
      fork
         begin
            fork
               #1 $display("n1");
               #2 $display("n2");
            join
            #1 $display("n3");
         end
         #1 $display("m1");
      join
      $display("nest %0t",$time);
      fork
         begin
            $display("x1");
         end
         begin
            $display("x2");
         end
      join
      $display("x3");
      fork
         n=100;
      join_any
      $display("n %0d",n);
      $display("PASSED");
      $finish;
   end
endmodule
