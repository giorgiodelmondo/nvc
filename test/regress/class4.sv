// Constructors, methods and static members
module class4;
   class Counter;
      int value = 5;
      string name;
      static int total;
      function new(int start = 1, string n = "none");
         value += start;
         name = n;
         total++;
      endfunction
      function void add(int x);
         value += x;
      endfunction
      function int get();
         return value;
      endfunction
      function Counter self();
         return this;
      endfunction
      task wait_add(int d, output int res);
         #(d);
         this.add(d);
         res = value;
      endtask
      static function int count();
         return total;
      endfunction
   endclass
   class Simple;
      int a, b = 3;
      int arr[4];
      int q[$];
      logic [7:0] l;
   endclass
   Counter c, d;
   Simple s, s2;
   int r;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   initial begin
      `CHK(c == null)
      c = new(3, "abc");
      `CHK(c.value == 8 && c.name == "abc")
      `CHK(c != null)
      d = new;
      `CHK(d.get() == 6)
      `CHK(d.get == 6)
      d.add(10);
      `CHK(d.get() == 16)
      `CHK(d.self().get() == 16)
      `CHK(d.self().value == 16)
      c.wait_add(7, r);
      `CHK($time == 7 && r == 15)
      `CHK(Counter::total == 2 && Counter::count() == 2 && c.total == 2)
      d = c;
      d.value = 99;
      `CHK(c.get() == 99 && c == d)
      s = new;
      `CHK(s.b == 3 && s.a == 0 && s.l === 8'hxx)
      s.arr[2] = 5; s.q.push_back(4); s.q.push_back(6); s.l[3] = 1;
      `CHK(s.arr[2] == 5 && s.q.size() == 2 && s.q[1] == 6 && s.l === 8'bxxxx1xxx)
      foreach (s.arr[i]) s.arr[i] = i;
      `CHK(s.arr[3] == 3)
      s2 = new s;
      s2.b = 44; s2.q.push_back(1);
      `CHK(s.b == 3 && s2.b == 44 && s2.arr[3] == 3 && s.q.size() == 2 && s2.q.size() == 3)
      if (s) r = 1; else r = 0;
      `CHK(r == 1)
      if (errs == 0) $display("PASSED");
   end
endmodule
