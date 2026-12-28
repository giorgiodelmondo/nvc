// Constant functions which call others that use parameters, and functions
// with the same name in different instances and generate blocks
module sub #(parameter W = 4, parameter type T = logic [W-1:0]) ();
   function automatic int ones();
      T t;
      t = '1;
      return $countones(t);
   endfunction
   function automatic int inner(input int k);
      return W * 2 + k;
   endfunction
   function automatic int outer(input int k);
      return inner(k) + 1;
   endfunction
   localparam ONES = ones();
   localparam OUTER = outer(0);
   logic [outer(1) - 1:0] v;
   int bits;
   initial bits = $bits(v);
endmodule

module blocks #(parameter N = 1) ();
   function automatic int lim(input int k);
      return k + N;
   endfunction
   int count, total;
   if (N == 1) begin : g
      function automatic int f(input int k); return k + 1; endfunction
      localparam Z = f(3);
      initial total = Z;
   end
   else begin : g
      function automatic int f(input int k); return N * k * 100; endfunction
      localparam Z = f(3);
      initial total = Z;
   end
   for (genvar i = 0; i < lim(2); i++) begin : l
      function automatic int f(input int k); return N * 10 + i + k; endfunction
      logic [f(1) - 1:0] v;
      initial begin
         #(i + 1) count += $bits(v);
      end
   end
endmodule

module constfn1;
   sub #(4) a ();
   sub #(8) b ();
   sub #(3, byte) c ();
   sub #(3, bit [11:0]) d ();
   blocks #(1) e ();
   blocks #(2) f ();

   function automatic int fact(input int k);
      if (k <= 1) return 1;
      else return k * fact(k - 1);
   endfunction
   localparam F5 = fact(5);

   initial begin
      #10;
      $display("%0d %0d %0d", a.ONES, a.OUTER, a.bits);
      $display("%0d %0d %0d", b.ONES, b.OUTER, b.bits);
      $display("%0d %0d %0d", c.ONES, c.OUTER, c.bits);
      $display("%0d %0d %0d", d.ONES, d.OUTER, d.bits);
      $display("%0d %0d", e.total, e.count);
      $display("%0d %0d", f.total, f.count);
      if (a.ONES == 4 && a.OUTER == 9 && a.bits == 10
          && b.ONES == 8 && b.OUTER == 17 && b.bits == 18
          && c.ONES == 8 && c.OUTER == 7 && c.bits == 8
          && d.ONES == 12 && d.OUTER == 7 && d.bits == 8
          && e.total == 4 && e.count == 11 + 12 + 13
          && f.total == 600 && f.count == 21 + 22 + 23 + 24
          && F5 == 120)
         $display("PASSED");
      else
         $display("FAILED");
   end
endmodule
