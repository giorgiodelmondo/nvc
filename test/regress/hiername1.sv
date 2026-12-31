// Members and elements in hierarchical names
package hiername1_pkg;
  typedef struct { logic [7:0] value; } f_t;
  typedef struct { f_t data; logic en; } e_t;
  typedef struct { e_t key[4][3]; e_t one[4]; logic [3:0] g; } r_t;
  typedef struct packed { logic [3:0] hi, lo; } b_t;
  typedef struct packed { b_t [2:0] q; logic v; } s_t;
endpackage

module leaf(input logic clk);
  hiername1_pkg::r_t r;
  hiername1_pkg::s_t s;
  always_ff @(posedge clk) begin
    for (int i = 0; i < 4; i++) begin
      r.one[i].data.value <= i + 1;
      r.one[i].en <= i[0];
      for (int j = 0; j < 3; j++) begin
        r.key[i][j].data.value <= 8'(10*i + j);
        r.key[i][j].en <= j == 1;
      end
    end
    s.q[1] <= 8'h5a;
    s.q[2] <= 8'hc3;
  end
endmodule

module mid(input logic clk);
  leaf l(clk);
endmodule

module chk;
  function automatic int sum(int e);
    int t = 0;
    for (int d = 0; d < 3; d++)
      t += hiername1.u.l.r.key[e][d].data.value;
    return t;
  endfunction

  int k = 2;
  wire [7:0] w = hiername1.u.l.r.key[1][2].data.value;
  wire en = hiername1.u.l.r.one[k].en;
  for (genvar g = 0; g < 4; g++) begin : gg
    wire [7:0] v = hiername1.u.l.r.one[g].data.value;
  end

  task check;
    if (sum(3) != 93 || w !== 12 || gg[3].v !== 4) $fatal(1, "elements");
    if (hiername1.u.l.r.one[k].data.value !== 3 || en !== 0)
      $fatal(1, "variable index");
    if (hiername1.u.l.s.q[1].lo !== 4'ha || hiername1.u.l.s.q[k].hi !== 4'hc)
      $fatal(1, "packed");
  endtask
endmodule

module ram;
  logic [38:0] core [0:7];
  typedef struct { int a; logic [3:0] b; } s_t;
  s_t s;
  int q[3];
endmodule

module bank;
  for (genvar g = 0; g < 2; g++) begin : l
    ram r();
  end
endmodule

module hiername1;
  logic clk = 0, c = 1;
  mid u(clk);
  chk v();
  bank b();

  initial begin
    #1 clk = 1;
    #1 v.check;
    v.k = 3;
    #1;
    if (v.en !== 1 || hiername1.u.l.r.one[v.k].data.value !== 4)
      $fatal(1, "index changes");

    // Assignment patterns take the type of an object of another instance
    hiername1.b.l[0].r.core = '{default: 39'h0};
    b.l[1].r.core = '{0: 39'h5, default: 39'h7f_0000_0001};
    b.l[1].r.s = '{a: 7, b: 4'h9};
    b.l[0].r.q = c ? '{1, 2, 3} : '{default: 0};
    b.l[0].r.s <= '{3, 4'h2};
    #1;
    if (b.l[0].r.core[3] !== 0 || b.l[1].r.core[0] !== 5
        || b.l[1].r.core[7] !== 39'h7f_0000_0001) $fatal(1, "core");
    if (b.l[1].r.s.a != 7 || b.l[1].r.s.b !== 9 || b.l[0].r.s.a != 3
        || b.l[0].r.s.b !== 2) $fatal(1, "structure");
    if (b.l[0].r.q[0] != 1 || b.l[0].r.q[2] != 3) $fatal(1, "array");
    $display("PASSED");
  end
endmodule
