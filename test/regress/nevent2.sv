// Named events of other scopes
module sub_ev3;
   event e;
   int n=0;
   always @(e) n++;
endmodule

module ev3_t(output logic done);
   initial done = 0;
   sub_ev3 u();
   initial begin : p
      event l;
      #1 ->u.e;
      #1 $display("n %0d",u.n);
      fork
         @(l) $display("local");
         #1 ->l;
      join
      fork
         begin
            @(u.e);
            $display("hier %0t",$time);
         end
         #1 ->u.e;
      join
      done = 1;
   end
endmodule

module sub_ev5;
   event e;
   int n;
   initial begin
      n=0;
      #1 ->e;
   end
endmodule

module ev5_t(output logic done);
   initial done = 0;
   sub_ev5 u();
   logic a=0;
   int x=0;
   initial begin
      wait(u.e.triggered);
      $display("h %0t",$time);
      #1 ->u.e;
   end
   always @(u.e) $display("ue %0t %b",$time, u.e.triggered);
   always @(posedge a or u.e) x++;
   initial begin
      #5 a=1;
      #1 $display("x %0d",x);
      @u.e $display("no");
   end
   initial #10 done = 1;
endmodule

module nevent2;
   logic d0;
   logic d1;
   ev3_t u0(d0);
   ev5_t u1(d1);
   initial begin
      wait (d0);
      wait (d1);
      $display("PASSED");
      $finish;
   end
endmodule
