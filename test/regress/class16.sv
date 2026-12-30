// Objects of a derived class made with class_scope::new

class base;
   int k;

   function new(int v = 1);
      k = v;
   endfunction

   virtual function int id();
      return 0;
   endfunction
endclass

class derived extends base;
   function new(int v = 7);
      super.new(v + 1);
   endfunction

   virtual function int id();
      return 5;
   endfunction
endclass

package pack;
   class other extends base;
      function new();
         super.new(33);
      endfunction

      virtual function int id();
         return 9;
      endfunction
   endclass
endpackage

module class16;
   base p;
   int  errors = 0;

   task check(int k, int id);
      if (p.k !== k || p.id() !== id) begin
         $display("FAILED -- got %0d %0d expected %0d %0d", p.k, p.id(),
                  k, id);
         errors++;
      end
   endtask

   initial begin
      p = derived::new(3);
      check(4, 5);
      p = derived::new;
      check(8, 5);
      p = pack::other::new;
      check(33, 9);
      p = pack::other::new();
      check(33, 9);
      if (errors == 0)
        $display("PASSED");
   end
endmodule
