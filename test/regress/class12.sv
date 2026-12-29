// Nested classes, scopes and arguments of methods
package q; class Pk; int a = 2; static int s = 7; virtual function int f(); return a; endfunction endclass
  typedef Pk pk_t; class Pd extends pk_t; function int f(); return super.f() * 10; endfunction endclass
  function automatic Pk mkpk(); Pd d = new; return d; endfunction
endpackage
module class12;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   import q::*;
   class Outer;
      class Inner; int z = 8; static int c = 3; function int dbl(); return z * 2; endfunction endclass
      typedef int num_t; typedef struct { num_t a, b; } pair_t;
      enum {OFF, ON} mode = ON;
      Inner in = new; pair_t p; num_t arr[] = '{1, 2, 3};
      const int k = 12; static const int sk = 13; localparam int L = 4; parameter int M = 5;
      function pair_t swap(); pair_t r; r.a = p.b; r.b = p.a; return r; endfunction
      function void none(); endfunction
      function logic [3:0] nib(input logic [7:0] x, input int hi = 1); return hi ? x[7:4] : x[3:0]; endfunction
      task automatic multi(input int n, output int o1, ref int o2, inout logic [3:0] o3);
         o1 = n; o2 = n + 1; o3 = o3 + 1; #1 o2++;
      endtask
   endclass
   module inner; q::Pk x = new; int got; initial got = x.f(); endmodule
   inner ii();
   Outer o; Outer::Inner oi; Outer::pair_t pr; pk_t pk; int a, b; logic [3:0] c = 1; Outer list[int];
   event started;
   function automatic int fact(Outer x, int n); if (n == 0) return x.k; return fact(x, n - 1) + 1; endfunction
   initial begin
      o = new; oi = o.in; `CHK(oi.dbl() == 16 && Outer::Inner::c == 3 && o.mode == Outer::ON)
      o.p = '{3, 4}; pr = o.swap(); `CHK(pr.a == 4 && pr.b == 3)
      `CHK(o.arr.size() == 3 && o.arr[2] == 3) o.arr = new[5](o.arr); `CHK(o.arr.size() == 5 && o.arr[1] == 2)
      `CHK(o.k == 12 && Outer::sk == 13 && Outer::L == 4 && Outer::M == 5)
      `CHK(o.nib(8'h5a) == 5 && o.nib(8'h5a, 0) == 10 && o.nib(.hi(0), .x(8'h71)) == 1)
      o.multi(5, a, b, c); `CHK(a == 5 && b == 7 && c == 2)
      pk = mkpk(); `CHK(pk.f() == 20 && Pk::s == 7 && q::Pk::s == 7) Pk::s++; `CHK(pk.s == 8)
      list[4] = o; list[9] = new; `CHK(list.num() == 2 && list[4].in.z == 8) list.delete(4); `CHK(list.num() == 1)
      `CHK(fact(o, 5) == 17 && ii.got == 2)
      o.none(); void'(o.nib(0));
      a = 0; for (Outer it = o; it != null; it = null) a++; `CHK(a == 1)
      `CHK($bits(o.in.z) == 32)
      if (o) a = 2; `CHK(a == 2) if (!o) a = 3; `CHK(a == 2) o = null; if (!o) a = 4; `CHK(a == 4)
      if (errs == 0) $display("PASSED");
   end
endmodule
