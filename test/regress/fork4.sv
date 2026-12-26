// Disable blocks and tasks from a fork
module fork4;
   int cnt = 0, total = 0;
   // disable an outer block from inside forks
   task automatic wd(input int d, output int r);
      begin : blk
         fork
            begin
               #d;
               r = 1;
               disable blk;
            end
            begin
               #10;
               r = 2;
               disable blk;
            end
         join
         $display("not here");
      end
      $display("wd %0d %0t", r, $time);
   endtask

   // disable the task
   task automatic tk(int d);
      fork
         begin
            #d;
            disable tk;
         end
         forever #1 cnt++;
      join
      $display("no");
   endtask

   task automatic nest;
      int a = 5;
      begin : o
         fork
            fork
               begin
                  #2;
                  a++;
                  disable o;
               end
               #50 $display("no1");
            join
            #60 $display("no2");
         join
         $display("no3");
      end
      $display("a %0d %0t", a, $time);
   endtask

   function automatic void bg(int n);
      int loc = n * 10;
      fork
         begin
            #n;
            loc++;
            total += loc;
         end
      join_none
   endfunction

   int r;
   int arr[4];
   initial begin
      wd(3, r);
      wd(20, r);
      tk(4);
      $display("tk %0d %0t", cnt, $time);
      nest;
      repeat (3) bg(1);
      bg(2);
      wait fork;
      $display("total %0d", total);
      foreach (arr[i]) fork
         automatic int j = i;
         begin
            #(4-j);
            arr[j] = $time;
         end
      join_none
      wait fork;
      $display("%0d %0d %0d %0d", arr[0], arr[1], arr[2], arr[3]);
      repeat (2) begin
         fork
            int s;
            begin
               s++;
               #1 $display("s %0d", s);
            end
         join
      end
      fork : tmo
         begin
            #5 $display("slow");
         end
         begin
            #1 $display("timeout");
            disable tmo;
         end
      join_any
      $display("tmo %0t", $time);
      #10;
      fork
         #1;
         #2;
         ;
      join_any
      $display("null %0t", $time);
      wait fork;
      $display("w %0t", $time);
      for (int i = 0; i < 20000; i++) begin
         fork
            automatic int q = i;
            begin
               #1;
               total += q;
            end
            begin
               #2;
            end
         join_any
         disable fork;
      end
      $display("many %0d %0t", total, $time);
      for (int i = 0; i < 3000; i++) fork
         automatic int q = i;
         begin
            @(r);
            total += q;
         end
      join_none
      #1 r = 77;
      #1 $display("wide %0d", total);
      $display("PASSED");
      $finish;
   end
endmodule
