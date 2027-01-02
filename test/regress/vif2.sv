// Virtual interfaces with parameters

interface pbus #(parameter W = 8, parameter type T = logic [W-1:0]) ();
  logic [W-1:0] d; T t; localparam H = W / 2; logic [H-1:0] h;
  function automatic int width(); return W; endfunction
  task automatic add(ref int x, input int by = 2); #1 x += by; endtask
  function automatic void twice(ref int x); x *= 2; endfunction
endinterface
class agent #(type VIF = virtual pbus#(8), int N = 1);
  VIF vif; static VIF st;
  function int get(); return vif.width() * N; endfunction
endclass
class cfg #(type T = int);
  static T db[string];
  static function void set(string k, T v); db[k] = v; endfunction
  static function bit get(string k, ref T v); if (!db.exists(k)) return 0; v = db[k]; return 1; endfunction
endclass
typedef virtual pbus#(16) v16_t;
typedef struct { v16_t a; int n; } s_t;
module sub(pbus b);
  initial begin virtual pbus#(16) v = b; cfg#(virtual pbus#(16))::set("x", v); cfg#(virtual pbus#(16))::set("y", b); end
endmodule
module leaf #(parameter W = 4); pbus #(W) in(); virtual pbus#(W) own = in; initial begin #1 own.d = '1; end endmodule
interface evt;
  logic clk = 0;
  logic [7:0] data = 0;
endinterface
module holder;
  virtual evt h;
endmodule
module order;
  evt a(), a2();
  virtual evt v = a;
  virtual evt w = v;
  int n, m;
  holder hi();
  class obj;
    virtual evt o;
    function new(virtual evt x); o = x; endfunction
  endclass
  obj c = new(w);
  always @(v.data) n++;
  always @(posedge w.clk) m++;
  initial begin
    if (c.o != a) $fatal(1, "initial value");
    #1 a.data = 1;
    a.clk = 1;
    #1 if (n != 1 || m != 1) $fatal(1, "events %0d %0d", n, m);
    v = a2;
    #1 a2.data = 4;
    #1;
    hi.h = order.a;
    hi.h.data = 9;
    if (a.data !== 9 || hi.h != a) $fatal(1, "other instance");
    hi.h = a2;
    if (hi.h.data !== 4 || !(hi.h == a2)) $fatal(1, "other instance 2");
  end
endmodule
module vif2;
  pbus b8(); pbus #(16) b16(); pbus #(.W(4)) b4(); sub s(b16); order ord(); leaf #(12) l(); leaf l4();
  agent a; agent #(v16_t, 3) a3; v16_t q[$]; v16_t v, w; s_t st; int err, x; virtual pbus#(4) v4; virtual pbus#(12) v12;
  `define CHK(x) if (!(x)) begin err++; $display("bad %0d", `__LINE__); end
  function v16_t pick(bit s, v16_t a, v16_t b); return s ? a : b; endfunction
  initial begin
    a = new; a3 = new; a.vif = b8; a3.vif = b16;
    `CHK(a.get() == 8) `CHK(a3.get() == 48)
    a3.vif.d = 16'h1234; `CHK(b16.d === 16'h1234) a3.vif.t = 16'hffee; `CHK(b16.t === 16'hffee)
    a3.vif.h = 8'h77; `CHK(b16.h === 8'h77) `CHK($bits(a3.vif.h) == 8) `CHK(a3.vif.W == 16) `CHK(a3.vif.H == 8)
    #1 `CHK(cfg#(virtual pbus#(16))::get("x", v)) `CHK(v == b16)
    `CHK(!cfg#(v16_t)::get("z", w)) `CHK(w == null)
    q.push_back(b16); q.push_back(v); `CHK(q[1].d == 16'h1234) st.a = b16; st.a.d = 5; `CHK(b16.d == 5)
    begin automatic int y = 4; v.twice(y); `CHK(y == 8) v.add(y); `CHK(y == 10) v.add(y, 5); `CHK(y == 15) end
    w = pick(1, v, null); `CHK(w == v) w = pick(0, v, null); `CHK(w == null)
    agent#(v16_t)::st = b16; `CHK(agent#(v16_t)::st.width() == 16)
    v4 = b4; v4.d = 3; `CHK(b4.d === 3) `CHK(l.in.d === 12'hfff) `CHK(l4.in.d === 4'hf)
    v12 = l.in; v12.d = 7; `CHK(l.in.d === 7) `CHK(v12 == l.own)
    v12 = null; v12 = vif2.l.own; `CHK(v12 == l.in)
    `CHK((err == 0 ? null : null) == null)
    fork begin @(b8.d or v == null); err += 100; end begin #1 b8.d = 3; #1 err -= 100; end join
    if (err == 0) $display("PASSED");
  end
endmodule
