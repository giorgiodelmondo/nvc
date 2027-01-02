// Virtual interfaces in classes, arrays, event controls and waits

interface bus (input logic clk);
  logic [7:0] data; logic valid = 0; int count = 0; int q[$];
  typedef enum logic [1:0] { IDLE, RUN } st_t;
  st_t st; event ev; real r; string s; wire [3:0] w; logic [3:0] wd;
  localparam LP = 42;
  assign w = wd + 1;
  modport mst (input clk, output data, valid, import send);
  modport slv (input clk, data, valid);
  task send(input logic [7:0] d, output int n);
    @(posedge clk); data <= d; valid <= 1; @(posedge clk); valid <= 0;
    count++; n = count;
  endtask
  function int sum(int a, int b); return a + b + count; endfunction
  function void bump(); count += 10; endfunction
endinterface

package p;
  class drv;
    virtual bus.mst vif; int n;
    function new(virtual bus.mst v); vif = v; endfunction
    task run(); for (int i = 0; i < 3; i++) vif.send(8'h10 + i, n); endtask
  endclass
  class mon;
    virtual bus vif; int sum;
    task run(); repeat (3) begin @(posedge vif.clk iff vif.valid); sum += vif.data; end endtask
  endclass
endpackage

module vif1;
  import p::*;
  logic clk = 0; always #5 clk = ~clk;
  bus b0(clk), b1(clk); bus arr[2](clk);
  virtual bus v = b0; virtual bus va[2]; virtual bus nul;
  drv d; mon m; int k, err = 0;
  `define CHK(x) if (!(x)) begin err++; $display("bad %0d", `__LINE__); end
  initial begin
    `CHK(v != null) `CHK(v == b0) `CHK(nul == null)
    va[0] = b0; va[1] = b1;
    d = new(b1); m = new; m.vif = b1;
    fork d.run(); m.run(); join
    `CHK(m.sum == 'h33) `CHK(d.n == 3) `CHK(b1.count == 3) `CHK(b0.count == 0)
    va[1].bump(); `CHK(b1.count == 13) `CHK(va[1].sum(1, 2) == 16)
    v.data = 8'ha5; `CHK(b0.data === 8'ha5) `CHK(v.data[7:4] == 4'ha)
    v.data[3:0] = 4'h7; `CHK(b0.data === 8'ha7)
    v.st = v.RUN; `CHK(b0.st == 1) `CHK(v.st.name() == "RUN") `CHK(v.LP == 42)
    v.q.push_back(4); v.q.push_back(5); `CHK(b0.q.size() == 2) `CHK(v.q[1] == 5)
    v.r = 1.5; v.s = "abc"; `CHK(b0.r == 1.5) `CHK(b0.s == "abc") `CHK(v.s.len() == 3)
    v.wd = 3; #1 `CHK(v.w == 4)
    fork begin @(v.ev); k = 1; end begin #1 ->b0.ev; end join `CHK(k == 1)
    fork begin wait (v.valid); k = 2; end begin #3 b0.valid = 1; end join `CHK(k == 2)
    v = arr[1]; v.data = 9; `CHK(arr[1].data === 9)
    v = b1; fork @(v.data) k = 3; begin #2 b1.data = 77; end join `CHK(k == 3)
    if (err == 0) $display("PASSED");
    $finish;
  end
endmodule
