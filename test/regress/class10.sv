// Objects in trees, instances and programs
module sub #(parameter int P = 1) (input logic clk);
   class C;
      static int cnt; int v = P;
      function new(); cnt++; endfunction
      function int get(); return v * P; endfunction
   endclass
   C c = new;
   int r, k1;
   always @(posedge clk) begin c.v++; r = c.get(); k1 = c.v; end
endmodule
program automatic prg;
   class Pc; int k = 3; task t(); #1 k++; endtask endclass
   Pc pc = new;
   initial begin pc.t(); if (pc.k != 4) $display("FAILED program"); #200; end
endprogram
module class10;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   logic clk = 0;
   sub #(2) u1(clk); sub #(3) u2(clk); prg p1();
   for (genvar i = 0; i < 2; i++) begin : g
      class G; int id = i; function int f(); return id + i; endfunction endclass
      G obj = new; int fv; initial fv = obj.f();
   end
   class Node;
      int v; Node next, kids[$]; string name; int m[string];
      Node parent;
      function new(int v, Node parent = null);
         this.v = v; this.parent = parent;
         if (parent != null) parent.kids.push_back(this);
         name = $sformatf("n%0d", v);
      endfunction
      function int depth();
         return parent == null ? 0 : parent.depth() + 1;
      endfunction
      function int count();
         count = 1;
         foreach (kids[i]) count += kids[i].count();
      endfunction
      function int calls();
         static int n = 0;
         n++; return n;
      endfunction
      function string path();
         if (parent) return {parent.path(), ".", name};
         return name;
      endfunction
   endclass
   class B0;
      int log[$];
      function new(); init(); endfunction
      virtual function void init(); log.push_back(0); endfunction
      virtual task go(int n); #n log.push_back(n); endtask
   endclass
   class B1 extends B0;
      int k = 5;
      function void init(); super.init(); log.push_back(k); endfunction
      task go(int n); super.go(n); #1; super.go(n + 1); endtask
   endclass
   class B2 extends B1;
      function void init(); super.init(); log.push_back(2); endfunction
      function B2 me(); return this; endfunction
   endclass
   class Shadow; int x = 1; function int f(int x); int y = this.x; return x * 10 + y; endfunction
      function int g(); begin int x = 7; return x + this.x; end endfunction endclass
   class Big; logic [99:0] w = 100'h123456789abcdef; real rr[3] = '{1.0, 2.0, 3.0}; bit [31:0] mem[256]; endclass
   function automatic void inc(ref int x); x++; endfunction
   function automatic void outp(output int x, inout int y); x = 5; y = y * 2; endfunction
   Node root, a, b, q[$]; B0 b0; B2 b2; Shadow sh; Big big, big2; int k, i1;
   initial begin
      #1 clk = 1; #1;
      `CHK(u1.r == 6 && u2.r == 12)
      `CHK(u1.k1 == 3 && g[0].fv == 0 && g[1].fv == 2)
      root = new(1); a = new(2, root); b = new(3, a); a = new(4, root);
      `CHK(root.count() == 4 && b.depth() == 2 && b.path() == "n1.n2.n3")
      root.next = a; a.next = b; root.next.next.v = 33; `CHK(b.v == 33)
      `CHK(!(b.next != null && b.next.v == 1))
      `CHK((b.next == null || b.next.v == 1))
      k = b.next != null ? b.next.v : -1; `CHK(k == -1)
      k = (b.next) ? b.next.v : -2; `CHK(k == -2)
      `CHK(root.calls() == 1 && a.calls() == 2)
      root.m["a"] = 1; root.m["b"] = 5; k = 0; foreach (root.m[s]) k += root.m[s]; `CHK(k == 6)
      `CHK(root.kids[1].name.len() == 2 && root.kids[0].kids[0].name == "n3")
      q = '{b, root, a}; q.sort() with (item.v); `CHK(q[0] == root && q[2] == b)
      `CHK(q.sum() with (item.v) == 38)
      q = q.find(n) with (n.parent == root); `CHK(q.size() == 1 && q[0] == a)
      inc(a.v); inc(root.m["a"]); `CHK(a.v == 5 && root.m["a"] == 2)
      outp(a.v, b.v); `CHK(a.v == 5 && b.v == 66)
      b2 = new; b0 = b2; `CHK(b2.log.size() == 3 && b2.log[1] == 0 && b2.log[2] == 2)
      b0.go(3); `CHK(b0.log.size() == 5 && b0.log[4] == 4 && $time == 10)
      `CHK(b2.me().me().k == 5)
      sh = new; `CHK(sh.f(2) == 21 && sh.g() == 8)
      big = new; big.mem[200] = 7; big.w[99:96] = 4'hf; big2 = new big; big2.mem[200]++; big2.rr[1] = 9.0;
      `CHK(big.mem[200] == 7 && big2.mem[200] == 8 && big2.w == 100'hf000000000123456789abcdef)
      `CHK(big.rr[1] == 2.0 && big2.rr[1] == 9.0 && big2.rr[2] == 3.0)
      // Many short-lived objects
      for (i1 = 0; i1 < 300000; i1++) begin a = new(i1); if (i1 % 1000 == 0) root.kids.push_back(a); end
      k = 0; foreach (root.kids[i]) k += root.kids[i].v % 1000; `CHK(root.kids.size() == 302 && k == 2 + 4 + 0 + 1)
      if (errs == 0) $display("PASSED");
   end
endmodule
