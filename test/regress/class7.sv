// Arrays, queues, structures and references with objects
module class7;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   class Item;
      rand int v; string s;
      function new(int v = 0); this.v = v; s = $sformatf("i%0d", v); endfunction
      function int get(); return v; endfunction
   endclass
   typedef struct { Item it; int k; string nm; } rec_t;
   typedef Item item_q[$];
   class Holder;
      Item a[2][3];
      Item q[$];
      Item m[string];
      Item d[];
      rec_t r;
      rec_t ra[2];
      Item one = new(7);
      mailbox #(Item) mb;
      real x = 1.5;
      logic [3:0][7:0] pk;
      function new();
         mb = new(2);
         foreach (a[i, j]) a[i][j] = new(i * 10 + j);
         d = new[3];
         foreach (d[i]) d[i] = new(i + 100);
      endfunction
      function void fill(int n);
         for (int i = 0; i < n; i++) begin
            Item t = new(i);
            q.push_back(t);
            m[t.s] = t;
         end
      endfunction
      function int total();
         foreach (q[i]) total += q[i].v;
      endfunction
      function item_q bigger(int n);
         bigger = q.find(x) with (x.v > n);
      endfunction
      function void swap(ref Item x, ref Item y);
         Item t; t = x; x = y; y = t;
      endfunction
      function automatic int fact(int n);
         return n <= 1 ? 1 : n * fact(n - 1);
      endfunction
   endclass
   Holder h; Item i0, i1; rec_t r; Item arr2[2][2]; Item dyn[]; item_q res;
   int k; string s;
   function automatic int sumup(Item list[$]);
      foreach (list[i]) sumup += list[i].get();
   endfunction
   function Item mk(int v); mk = new(v); endfunction
   initial begin
      h = new;
      `CHK(h.a[1][2].v == 12 && h.a[0][1].get() == 1)
      `CHK(h.d.size() == 3 && h.d[2].v == 102)
      h.a[1][2].v = 5; `CHK(h.a[1][2].v == 5)
      h.fill(5); `CHK(h.total() == 10 && h.q.size() == 5)
      `CHK(h.m["i3"].v == 3 && h.m.exists("i4") && !h.m.exists("i9"))
      `CHK(h.m["i3"] == h.q[3])
      res = h.bigger(2); `CHK(res.size() == 2 && res[0].v == 3)
      h.r.it = h.q[4]; h.r.k = 3; h.r.nm = "zz";
      `CHK(h.r.it.v == 4 && h.r.k == 3 && h.r.nm == "zz")
      r = h.r; `CHK(r.it == h.q[4] && r.it.s == "i4")
      h.ra[1] = r; `CHK(h.ra[1].it.get() == 4 && h.ra[0].it == null)
      r.it.v = 40; `CHK(h.q[4].v == 40)
      `CHK(h.one.v == 7 && h.x == 1.5 && h.fact(5) == 120)
      h.pk = 32'h01020304; h.pk[2] = 8'hff; `CHK(h.pk == 32'h01ff0304 && h.pk[1] == 3)
      h.pk[0][3:0] = 4'ha; `CHK(h.pk[0] == 8'h0a)
      i0 = mk(1); i1 = mk(2); h.swap(i0, i1); `CHK(i0.v == 2 && i1.v == 1)
      h.swap(h.q[0], h.q[1]); `CHK(h.q[0].v == 1 && h.q[1].v == 0)
      arr2[1][0] = i0; `CHK(arr2[1][0].v == 2 && arr2[0][0] == null)
      dyn = new[2]; dyn[1] = i1; dyn[1].v++; `CHK(i1.v == 2)
      dyn[1].v += 5; `CHK(i1.v == 7) i1.v--; `CHK(i1.v == 6)
      `CHK(sumup(h.q) == 46)
      h.mb.put(i0); `CHK(h.mb.num() == 1) h.mb.get(i1); `CHK(i1 == i0)
      h.q.delete(0); `CHK(h.q.size() == 4 && h.q[0].v == 0)
      h.q = {h.q, i0}; `CHK(h.q.size() == 5 && h.q[4] == i0)
      h.q.delete(); `CHK(h.q.size() == 0)
      s = {h.r.it.s, "-", h.one.s}; `CHK(s == "i4-i7")
      foreach (h.a[i, j]) k += h.a[i][j].v; `CHK(k == 0 + 1 + 2 + 10 + 11 + 5)
      case (h.one.v) 7: k = 1; default: k = 0; endcase `CHK(k == 1)
      h.one = null; `CHK(h.one == null)
      begin
         Item loc = mk(33); automatic Item l2 = loc;
         `CHK(l2.v == 33)
         i0 = (k == 1) ? loc : null; `CHK(i0.v == 33)
      end
      fork
         begin #1 k = 9; end
      join_none
      #2 `CHK(k == 9)
      if (errs == 0) $display("PASSED");
   end
endmodule
