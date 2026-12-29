// Classes used and declared in generate blocks
module class11;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   function int helper(int x); return x + 1; endfunction
   class A;
      static int n; int v;
      function new(int v); this.v = helper(v); n++; endfunction
      virtual function int get(); return v; endfunction
      function int twice(); return helper(get()) * 2; endfunction
   endclass
   class B extends A;
      function new(int v); super.new(v); endfunction
      function int get(); return super.get() + 100; endfunction
   endclass
   A shared; int seen[4];
   function A make(int v); B b = new(v); return b; endfunction
   for (genvar i = 0; i < 2; i++) begin : g
      A mine; int r;
      class L extends A;
         function new(); super.new(i); endfunction
         function int get(); return i * 1000 + helper(i); endfunction
      endclass
      initial begin
         L l;
         #(i + 1) mine = make(i); r = mine.get();
         if (shared == null) shared = mine;
         l = new; mine = l; seen[i] = mine.get() + l.twice();
      end
   end
   if (1) begin : h
      B hb; initial begin hb = new(5); seen[2] = hb.get(); end
   end
   initial begin
      #5 `CHK(shared != null && shared.get() == 101 && A::n == 5)
      `CHK(g[0].r == 101 && g[1].r == 102 && seen[2] == 106)
      `CHK(seen[0] == 1 + 4 && seen[1] == 1002 + 2006)
      if (errs == 0) $display("PASSED");
   end
endmodule
