module nblocal1; nblocal1_wait w(); reg [2:0] a=0, b; reg [2:0] tt;
 task set; input [2:0] bits; reg [2:0] t1; begin t1 <= bits; #1 b <= t1; end endtask
 task s2; input [2:0] bits; reg [2:0] t2; begin t2 <= #1 bits; #2 b <= t2; end endtask
 function [2:0] f(input [2:0] x); reg [2:0] n; begin n = x + 1; f = n; end endfunction
 initial begin #1 set(3'd2); #1 $display("%0d %0d 2 2", b, set.t1); set(5); #1 $display("%0d 5",b); s2(3); #1 $display("%0d 3", b); end
endmodule

// Processes which wait for variables of a static task or a block
module nblocal1_wait;
   initial begin : b
      reg [2:0] t;
      fork
         @t $display("t %0t", $time);
         #12 t = 1;
      join
   end

   task tt;
      int v;
      fork
         @v $display("v %0t", $time);
         #11 v = 4;
      join
   endtask
   initial tt;

   initial begin : c
      reg [2:0] x;
      #15 x <= 3;
      #1 $display("%0d", x);
      x <= #2 4;
      #1 $display("%0d", x);
      #2 $display("%0d", x);
   end
endmodule
