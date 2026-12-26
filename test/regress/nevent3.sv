// Named events connected to ports
module sub(input event i, output int c);
   initial c=0;
   always @(i) c++;
endmodule

module gen(output event o);
   initial begin
      #2 ->o;
      #2 ->o;
   end
endmodule

module mid(input event m);
   int q;
   sub z(.i(m), .c(q));
endmodule

module nevent3;
   event a, w;
   int c, d;
   int k=0;
   sub s(a, c);
   sub s2(.i(), .c(d));
   gen g(w);
   mid mm(a);
   always @w k++;
   initial begin
      #1 ->a;
      ->a;
      #1 $display("c %0d",c);
      ->a;
      #0;
      ->a;
      #1 $display("c %0d %0d",c, d);
      #5 $display("k %0d q %0d",k, mm.q);
      $display("PASSED");
      $finish;
   end
endmodule
