// Inheritance, virtual methods and $cast
module class5;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   virtual class Shape;
      protected int id;
      string name = "shape";
      function new(int id);
         this.id = id;
      endfunction
      pure virtual function int area();
      virtual function string describe();
         return $sformatf("%s %0d area %0d", name, id, area());
      endfunction
      virtual task run(output int t);
         #1 t = 1;
      endtask
      function int plain(); return 1; endfunction
   endclass
   class Rect extends Shape;
      int w, h;
      string name = "rect";
      function new(int id, int w, int h);
         super.new(id);
         this.w = w;
         this.h = h;
      endfunction
      function int area();
         return w * h;
      endfunction
      virtual task run(output int t);
         int x;
         super.run(x);
         #5 t = x + 10;
      endtask
      function int plain(); return 2; endfunction
   endclass
   class Square extends Rect;
      function new(int id, int w);
         super.new(id, w, w);
      endfunction
      virtual function string describe();
         return {"square:", super.describe()};
      endfunction
   endclass
   class Other extends Shape;
      function new(); super.new(77); endfunction
      function int area(); return -1; endfunction
   endclass
   class Auto extends Square;
      int extra = 9;
      function new(); super.new(1, 2); extra++; endfunction
   endclass
   class Ext extends Shape(5);
      int z = 4;
      function int area(); return z; endfunction
   endclass
   Shape sh; Rect rc; Square sq; Other ot; Auto au; Ext ex;
   Shape list[$]; Shape arr[3]; Shape aa[string];
   mailbox #(Shape) mb = new;
   int t, ok;
   initial begin
      rc = new(1, 2, 3); sq = new(2, 5); ot = new; au = new; ex = new;
      sh = rc;
      `CHK(sh.area() == 6) `CHK(sh.plain() == 1) `CHK(rc.plain() == 2)
      `CHK(sh.name == "shape" && rc.name == "rect")
      `CHK(sh.describe() == "shape 1 area 6")
      sh.run(t);
      `CHK(t == 11 && $time == 6)
      sh = sq;
      `CHK(sh.describe() == "square:shape 2 area 25")
      `CHK($cast(rc, sh)) `CHK(rc.w == 5)
      ok = $cast(ot, sh); `CHK(ok == 0 && ot != null)
      sh = ot; ok = $cast(rc, sh); `CHK(ok == 0)
      `CHK($cast(sq, null) && sq == null)
      sh = au; `CHK(au.extra == 10 && sh.area() == 4)
      $cast(sq, sh);
      `CHK(ex.area() == 4 && ex.describe() == "shape 5 area 4")
      list.push_back(au); list.push_back(ex); list.push_back(ot);
      t = 0; foreach (list[i]) t += list[i].area();
      `CHK(t == 7)
      arr[1] = ex; `CHK(arr[1].area() == 4 && arr[0] == null)
      aa["x"] = ot; `CHK(aa["x"].area() == -1)
      mb.put(rc); mb.get(sh); `CHK(sh == rc)
      if (errs == 0) $display("PASSED");
   end
endmodule
