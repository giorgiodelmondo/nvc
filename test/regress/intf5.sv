// Ports and drivers connected to signals in an interface, tasks with
// arguments associated by name and calls in an array of interfaces
interface sig;
  logic [7:0] a, c;
  wire [7:0]  w;
  wire [1:0]  z;
  logic [1:0] e;
  logic [7:0] m [2];
  struct packed { logic [3:0] h, l; } p;
  modport o(output a, w, z, p, e, m);
endinterface

interface mem_if(input logic clk);
  logic [7:0] ram [0:15];
  logic [3:0] a;
  logic       we;
  logic [7:0] wd, rd;

  modport ram_p(input clk, a, we, wd, output rd, ref ram);

  task automatic write(input [3:0] ad, input [7:0] dd);
    @(posedge clk);
    a <= ad;
    wd <= dd;
    we <= 1;
    @(posedge clk);
    we <= 0;
  endtask

  task read(input [3:0] ad, output [7:0] dd);
    a = ad;
    #1 dd = rd;
  endtask

  function logic odd();
    return ^wd;
  endfunction
endinterface

module drv(input logic [7:0] i, output logic [7:0] o);
  assign o = i + 1;
endmodule

module pull(inout wire q, input logic en);
  assign q = en ? 1'b0 : 1'bz;
endmodule

module u(sig.o b);
  logic [7:0] k = 5;
  drv d1(k, b.a), d2(b.a, b.w), d3(.i(k), .o({b.p.l, b.p.h})), d4(k, b.m[1]);
  pull x0(b.z[0], b.e[0]), x1(b.z[1], b.e[1]);
  pullup p0(b.z[0]);
  pullup p1(b.z[1]);
  initial begin
    b.e = 2'b01;
    #2 b.e = 2'b10;
    b.m[0] = 3;
  end
endmodule

module ram(mem_if.ram_p m);
  always @(posedge m.clk) if (m.we) m.ram[m.a] <= m.wd;
  assign m.rd = m.ram[m.a];
endmodule

module intf5;
  logic       clk = 0;
  logic [7:0] x;

  sig    b();
  mem_if mi[2](clk);

  u   u1(b);
  drv d5(.i(b.w), .o(b.c));
  ram r[2](mi);

  always #5 clk = ~clk;

  always @(posedge b.e[1]) $display("posedge");

  function automatic logic [7:0] total();
    total = 0;
    foreach (mi[1].ram[i])
      if (!$isunknown(mi[1].ram[i])) total += mi[1].ram[i];
  endfunction

  initial begin
    #1 $display("%h %h %b %h %h", b.a, b.w, b.z, b.p, b.m[1]);
    #2 $display("%b %h %h", b.z, b.m[0], b.c);
    if (b.a inside {[5:7]}) $display("inside");
    wait (b.a == 6);
    force b.a = 9;
    #1 $display("%h", b.w);
    release b.a;
    #1 $display("%h", b.w);
    mi[1].we = 0;
    mi[1].write(3, 8'h42);
    mi[1].write(.dd(8'h11), .ad(4));
    #7 mi[1].read(3, x);
    $display("%h %h %b", x, total(), mi[1].odd());
    mi[1].ram[7][3:0] = 4'hf;
    $display("%b", mi[1].ram[7]);
    $finish;
  end
endmodule
