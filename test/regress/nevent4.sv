// Arrays of named events
module ev7_t(output logic done);
   initial done = 0;
   event arr[4];
   event m[2][3];
   int h[4];
   int k=1, z=0;
   always @(arr[0]) h[0]++;
   always @(arr[1]) h[1]++;
   always @(arr[k]) h[2]++;
   always @(m[1][k]) h[3]++;
   initial begin
      #1 ->arr[0];
      #1 ->arr[1];
      #1 ->arr[2];
      #1 $display("%0d %0d %0d",h[0],h[1],h[2]);
      k=2;
      #1 ->arr[1];
      #1 ->arr[2];
      #1 ->m[1][1];
      #1 ->m[1][2];
      #1 ->m[0][2];
      #1 k=9;
      ->arr[k];
      #1 $display("%0d %0d %0d %0d",h[0],h[1],h[2],h[3]);
      done = 1;
   end
endmodule

module ev8_t(output logic done);
   initial done = 0;
   event arr[4];
   int h[4];
   logic [3:0] v = 0;
   int vh = 0;
   initial begin
      for (int i = 0; i < 4; i++) fork
         automatic int j = i;
         forever begin
            @(arr[j]);
            h[j]++;
         end
      join_none
      fork
         automatic int m = 2;
         begin
            @(v[m]);
            vh++;
         end
      join_none
   end
   task automatic waitfor(int n);
      @(arr[n]);
      $display("got %0d at %0t", n, $time);
   endtask

   initial fork
      waitfor(3);
      waitfor(1);
   join
   initial begin
      int k;
      k = 0;
      #1;
      repeat (6) begin
         -> arr[k];
         k = (k + 1) % 4;
         #1;
      end
      v[2] = 1;
      #1 $display("%0d %0d %0d %0d / %0d", h[0], h[1], h[2], h[3], vh);
      done = 1;
   end
endmodule

module nevent4;
   logic d0;
   logic d1;
   ev7_t u0(d0);
   ev8_t u1(d1);
   initial begin
      wait (d0);
      wait (d1);
      $display("PASSED");
      $finish;
   end
endmodule
