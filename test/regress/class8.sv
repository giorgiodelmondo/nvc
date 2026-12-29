// Classes used in the way of a testbench
interface bus_if(input logic clk); logic [7:0] d; logic v; endinterface
package tb_pkg;
   typedef enum {IDLE, BUSY} state_e;
   class Txn;
      static int next_id;
      const int id;
      bit [7:0] data;
      function new(bit [7:0] data = 0);
         this.data = data; id = next_id++;
      endfunction
      virtual function Txn clone();
         Txn t = new(data); return t;
      endfunction
      virtual function void print(string pfx = "");
         $display("%stxn %0h", pfx, data);
      endfunction
      function bit compare(Txn o); return o != null && o.data == data; endfunction
   endclass
   class ErrTxn extends Txn;
      bit err = 1;
      function new(bit [7:0] data = 0); super.new(data); endfunction
      function Txn clone(); ErrTxn t = new(this.data); t.err = err; return t; endfunction
      function void print(string pfx = "");
         super.print({pfx, "err "});
      endfunction
   endclass
   class Queue;
      protected Txn items[$];
      local int hi;
      function void push(Txn t); items.push_back(t); if (items.size() > hi) hi = items.size(); endfunction
      function Txn pop(); return items.pop_front(); endfunction
      function int size(); return items.size(); endfunction
      function int high(); return hi; endfunction
   endclass
   class Driver;
      mailbox #(Txn) mb; string name; int cnt; state_e st = IDLE;
      function new(string name, mailbox #(Txn) mb); this.name = name; this.mb = mb; endfunction
      task run();
         Txn t;
         forever begin
            mb.get(t);
            st = BUSY;
            #3;
            t.print({name, ": "});
            cnt++;
            st = IDLE;
         end
      endtask
   endclass
   class Config;
      static local Config inst;
      int depth = 4;
      protected function new(); endfunction
      static function Config get();
         if (inst == null) inst = new();
         return inst;
      endfunction
   endclass
   virtual class Base; pure virtual task body(int n); endclass
   class Seq extends Base;
      int log[$];
      task body(int n);
         for (int i = 0; i < n; i++) begin
            automatic int k = i;
            fork begin #(k * 2 + 1); log.push_back(k); end join_none
         end
         wait fork;
      endtask
   endclass
endpackage
module class8;
   import tb_pkg::*;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   mailbox #(Txn) mb = new();
   event go;
   Driver dr; Queue q; Txn t, u; ErrTxn e; Seq sq; Base b;
   initial begin @go; dr.run(); end
   initial begin
      dr = new("drv", mb);
      -> go;
      t = new(8'h11); e = new(8'h22);
      `CHK(t.id == 0 && e.id == 1)
      mb.put(t); u = e; mb.put(u.clone());
      #10 `CHK(dr.cnt == 2 && dr.st == IDLE && dr.st.name() == "IDLE")
      u = e.clone(); `CHK(u.compare(e) && u != e && u.id == 3)
      `CHK($cast(e, u) && e.err)
      q = new; q.push(t); q.push(e); `CHK(q.size() == 2)
      u = q.pop(); `CHK(u == t && q.size() == 1 && q.high() == 2)
      begin Config c = Config::get(); c.depth = 9; end `CHK(Config::get().depth == 9)
      sq = new; b = sq; b.body(3); `CHK(sq.log.size() == 3 && sq.log[2] == 2)
      if (errs == 0) $display("PASSED");
      $finish;
   end
endmodule
