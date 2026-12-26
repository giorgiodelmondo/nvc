// Triggering and waiting for named events
module nevent1;
   event e, f;
   event arr[3];
   int n=0, m=0, k=0;
   logic clk=0;
   initial forever begin
      @(e);
      n++;
   end
   always @e m++;
   always @(e or posedge clk) k++;
   initial begin
      #1 ->e;
      -> e;
      #1 $display("a %0d %0d %0d",n,m,k);
      ->e;
      #0 $display("b %0d %0d %0d",n,m,k);
      ->e;
      #0 $display("c %0d %0d %0d",n,m,k);
      clk=1;
      #1 $display("d %0d %0d %0d",n,m,k);
      $display("t0 %b", e.triggered);
      ->e;
      $display("t1 %b", e.triggered);
      #0 $display("t2 %b", e.triggered);
      #1 $display("t3 %b", e.triggered);
      fork
         begin
            wait(f.triggered);
            $display("w %0t",$time);
         end
         begin
            #2 ->f;
         end
      join
      fork
         begin
            @(arr[1]);
            $display("arr1 %0t",$time);
         end
         begin
            #1 ->arr[0];
            #1 ->arr[1];
         end
      join
      ->>e;
      $display("nb %b", e.triggered);
      #1 $display("nb2 %0d",n);
      ->> #3 e;
      #2 $display("nb3 %0d",n);
      #2 $display("nb4 %0d",n);
      $display("PASSED");
      $finish;
   end
endmodule
