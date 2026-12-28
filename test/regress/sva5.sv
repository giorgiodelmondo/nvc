// Named properties, clocks and default conditions of concurrent assertions
// Every action block prints the time and the name of the assertion

package sva5_pack;
  typedef struct packed { logic v; logic [7:0] d; } pkt_t;
  typedef enum logic [1:0] { IDLE, RUN, DONE } st_t;
  sequence s2(x, y); x ##1 y; endsequence
  property follows(x, y, int n = 1); x |-> ##n y; endproperty
  function automatic logic odd(input logic [7:0] x); return ^x; endfunction
  int shared = 0;
endpackage
module names_sub(input logic clk, input sva5_pack::pkt_t p, output logic o);
  import sva5_pack::*;
  st_t st = IDLE;
  logic [3:0] mem [0:3];
  int idx = 0;
  always @(posedge clk) begin o <= p.v; mem[idx % 4] <= p.d[3:0]; idx <= idx + 1; st <= st == DONE ? IDLE : st_t'(st + 1); end
  u_v: assert property (@(posedge clk) p.v |=> o) else $display("%0t u_v", $time);
  u_o: assert property (@(posedge clk) $fell(p.v) |-> o) else $display("%0t u_o", $time);
  u_st: assert property (@(posedge clk) st == RUN |=> st == DONE) else $display("%0t u_st", $time);
  u_odd: assert property (@(posedge clk) p.v |-> odd(p.d)) else $display("%0t u_odd %h", $time, $sampled(p.d));
  u_mem: assert property (@(posedge clk) idx > 1 |-> mem[0] == 4'h5) else $display("%0t u_mem %h", $time, $sampled(mem[0]));
  u_midx: assert property (@(posedge clk) idx > 0 |-> mem[(idx - 1) % 4] == $past(p.d[3:0])) else $display("%0t u_midx", $time);
  u_pk: assert property (@(posedge clk) follows(p.v, !p.v)) else $display("%0t u_pk", $time);
  u_pk2: assert property (@(posedge clk) sva5_pack::follows(.x(p.v), .n(2), .y(p.v))) else $display("%0t u_pk2", $time);
  u_ins: assert property (@(posedge clk) p.d inside {[0:7], 8'h1F}) else $display("%0t u_ins", $time);
  u_clk: assert property (@(posedge clk) clk == 0) else $display("%0t u_clk", $time);
  u_neg: assert property (@(negedge clk) clk == 1) else $display("%0t u_neg", $time);
  u_edge: cover property (@(edge clk) 1) ;
  u_iff: cover property (@(posedge clk iff p.v) 1);
  u_time: assert property (@(posedge clk) $time < 50) else $display("%0t u_time", $time);
  u_sh: assert property (@(posedge clk) shared == 0) else $display("%0t u_sh", $time);
  u_past: assert property (@(posedge clk) $past(p) == p || 1) ;
  u_cond: assert property (@(posedge clk) (p.v ? p.d[0] : 1'b1)) else $display("%0t u_cond", $time);
  // conflicts with a name of the package
  logic x = 0;
  u_x: assert property (@(posedge clk) x == 0) else $display("%0t u_x", $time);
endmodule
module names;
  logic clk = 0, o; sva5_pack::pkt_t p = '0;
  int fails = 0;
  names_sub u(.*);
  task fail(input string s); fails++; $display("%0t task %s", $time, s); endtask
  h1: assert property (@(posedge clk) u.st !== sva5_pack::DONE) else fail("h1");
  h2: assert property (@(posedge u.clk) u.mem[1] !== 4'h2) else begin int k; k = fails; $display("%0t h2 %0d", $time, k); fails <= fails + 1; end
  initial begin
    for (int i = 0; i < 6; i++) begin
      p.v = i[0]; p.d = i == 0 ? 5 : i == 3 ? 8'h33 : i + 1;
      if (i == 4) sva5_pack::shared = 1;
      #5 clk = 1; #5 clk = 0;
    end
    #1 $display("fails %0d", fails);
  end
endmodule

interface sva5_if(input logic clk); logic v = 0, r = 0;
  modport mon(input clk, v, r);
endinterface
module watcher(sva5_if.mon b, input logic rst);
  default clocking @(posedge b.clk); endclocking
  m1: assert property (disable iff (rst) b.v |=> b.r) else $display("%0t m1", $time);
  m2: assert property (@(posedge b.clk) disable iff (rst || !$isunknown(b.r) && b.r) b.v |-> ##2 0) else $display("%0t m2", $time);
endmodule
module late(input logic clk, rst, a);
  // the defaults come after the assertions and generate blocks
  if (1) begin : g
    l1: assert property (@(posedge clk) a) else $display("%0t l1", $time);
    if (1) begin : h
      default disable iff (0);
      l2: assert property (@(posedge clk) a) else $display("%0t l2", $time);
    end
  end
  l3: assert property (a) else $display("%0t l3", $time);
  l4: assert property (disable iff (1'b0) a) else $display("%0t l4", $time);
  default disable iff (rst);
  default clocking c1;
  clocking c1 @(posedge clk); input a; endclocking
  l5: assert property (@c1 a) else $display("%0t l5", $time);
  l6: assert property (@(c1) a) else $display("%0t l6", $time);
endmodule
module gated(input logic clk);
  // derived clocks and data changed in the same time step as the clock
  logic en = 1, d = 0, q = 0; wire gclk; reg ck2 = 0;
  assign gclk = clk & en;
  always @(posedge clk) begin d = ~d; ck2 <= 1; end   // blocking: race free with samples
  always @(negedge clk) begin en = ~en; ck2 <= 0; end
  int n1 = 0, n2 = 0, n3 = 0;
  k1: assert property (@(posedge clk) d == n1[0]) n1++; else $display("%0t k1", $time);
  k2: assert property (@(posedge gclk) d |-> 0) else begin n2++; $display("%0t k2", $time); end
  k3: assert property (@(posedge ck2) d == $past(d)) else begin n3++; $display("%0t k3", $time); end
  // changes two times in the time step
  logic z = 0;
  always @(posedge clk) begin z = 1; z <= 0; end
  k4: assert property (@(posedge clk) !z) else $display("%0t k4", $time);
  k5: assert property (@(posedge ck2) !z) else $display("%0t k5", $time);
endmodule
module clocks;
  logic clk = 0, rst = 0, a = 0;
  sva5_if i(clk); watcher m(i, rst); late l(clk, rst, a); gated g(clk);
  initial repeat (14) #5 clk = ~clk;
  initial begin
    #2 i.v = 1; #10 rst = 1; #10 rst = 0; a = 1; #10 a = 0; i.r = 1; #10 i.r = 0;
  end
endmodule

module nested;
  logic clk = 0, a = 1; wire w; logic [3:0] v = 0; int f = 0;
  assign w = a;
  module inner(input logic x);
    default clocking @(posedge clk); endclocking
    i1: assert property (x) else $display("%0t i1", $time);
    module inner2; i2: assert property (x |=> x) else $display("%0t i2", $time); endmodule
    inner2 z();
  endmodule
  inner n(w);
  r1: restrict property (@(posedge clk) 0);
  p1: assert property (@(posedge clk) w == 1) else $display("%0t p1", $time);
  p2: assume property (@(posedge clk) $stable(v)) else $display("%0t p2 %0d %0d", $time, v, $past(v));
  p3: assert property (@(posedge clk) disable iff (f > 1) a |-> ##[1:2] f) else begin $display("%0t p3", $time); end
  p4: assert property (@(posedge clk) @(posedge clk) a) else $display("%0t p4", $time);
  p5: assert property (@(posedge clk) not not a) else $display("%0t p5", $time);
  p6: assert property (@(posedge clk) ((((a)) ##1 (a)))) else $display("%0t p6", $time);
  p7: assert property (@(posedge clk) (a) ##1 (a) |-> (a)) else $display("%0t p7", $time);
  p8: assert property (@(posedge clk) !(a) || (a)) else $display("%0t p8", $time);
  p9: assert property (@(posedge clk) (a ##1 a)[*2]) else $display("%0t p9", $time);
  initial repeat (11) #5 clk = !clk;
  initial begin
    #7 force w = 0; #10 release w; #10 a = 0; #1 a = 1; v = v + 1; #10 v = 5; a = 0;
  end
endmodule

module sva5;
  names u1();
  clocks u2();
  nested u3();
endmodule
