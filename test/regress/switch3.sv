// Bidirectional switches with delays

module sub1(inout a, inout b, input en);
   tranif1 #(3, 5) t1(a, b, en);
endmodule

module sub2(inout a, inout b, input en);
   rtranif0 #(2) (a, b, en);
endmodule

module switch3;
   wire a1, b1, a2, b2;
   reg  r, en;
   int  errors = 0;

   assign a1 = r;
   assign a2 = r;

   sub1 u1(a1, b1, en);
   sub2 u2(a2, b2, en);

   task check(logic got, logic expect);
      if (got !== expect) begin
         $display("FAILED -- %0t got %b expected %b", $time, got, expect);
         errors++;
      end
   endtask

   initial begin
      r = 1;
      en = 0;
      #10 check(b1, 1'bz);
      check(b2, 1'b1);
      en = 1;
      #2 check(b1, 1'bz);
      #1 check(b2, 1'bz);
      #1 check(b1, 1'b1);
      en = 0;
      #4 check(b1, 1'b1);
      check(b2, 1'b1);
      #2 check(b1, 1'bz);
      if (errors == 0)
        $display("PASSED");
   end
endmodule
