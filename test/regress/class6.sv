// Classes in packages and in the compilation unit scope
package p;
   typedef class Node;
   int pvar = 3;
   class List;
      Node head;
      int n;
      function void push(int v);
         Node x = new(v);
         x.next = head;
         head = x;
         n++;
      endfunction
      function int sum();
         Node it = head;
         sum = 0;
         while (it != null) begin
            sum += it.val;
            it = it.next;
         end
      endfunction
      extern function int twice(int x = 2);
      extern task delay(int d);
      extern function new(int n0);
   endclass
   class Node;
      int val; Node next;
      static int made = 0;
      function new(int v); val = v; made++; endfunction
      virtual function string id(); return "node"; endfunction
      static function Node create(int v);
         Node n = new(v);
         return n;
      endfunction
   endclass
   function int List::twice(int x = 2);
      return 2 * x + pvar;
   endfunction
   task List::delay(int d);
      #d n = n + 100;
   endtask
   function List::new(int n0);
      n = n0;
   endfunction
   List shared = new(50);
   typedef enum {RED, GREEN} col_t;
   class E;
      typedef enum {A, B, C} st_t;
      localparam W = 4;
      st_t st = B;
      logic [W-1:0] w = '1;
      function bit is_b(); return st == B; endfunction
   endclass
endpackage
class UnitC;
   int u = 8;
   virtual function int f(); return u; endfunction
endclass
UnitC ug = new;
module class6;
   import p::*;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   class MyNode extends p::Node;
      function new(); super.new(7); endfunction
      function string id(); return "mine"; endfunction
   endclass
   class D extends UnitC;
      function int f(); return super.f() + 1; endfunction
      task spawn(int k);
         fork
            begin #3 u = k; end
            begin #1 u++; end
         join_none
      endtask
   endclass
   List l; Node n; MyNode m; E e; UnitC uc; D dd;
   E::st_t s;
   initial begin
      l = new(0);
      for (int i = 0; i < 5; i++) l.push(i);
      `CHK(l.sum() == 10 && l.n == 5 && Node::made == 5)
      `CHK(l.twice() == 7 && l.twice(5) == 13)
      l.delay(4); `CHK(l.n == 105 && $time == 4)
      `CHK(shared.n == 50) `CHK(p::shared.twice(1) == 5)
      n = p::Node::create(9); `CHK(n.val == 9 && n.id() == "node")
      m = new; n = m; `CHK(n.val == 7 && n.id() == "mine" && p::Node::made == 7)
      e = new; `CHK(e.is_b() && e.w == 15 && e.st.name() == "B")
      s = E::C; e.st = s; `CHK(!e.is_b() && E::W == 4)
      `CHK(ug.f() == 8)
      dd = new; uc = dd; `CHK(uc.f() == 9)
      dd.spawn(30); #2 `CHK(dd.u == 9) #2 `CHK(dd.u == 30)
      if (errs == 0) $display("PASSED");
   end
endmodule
