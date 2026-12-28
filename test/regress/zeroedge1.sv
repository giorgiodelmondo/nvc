// The first value of a net or of a variable with a continuous assignment
// is an edge at time zero, and always_comb starts after the other
// procedures

interface zif;
  logic rst_n = 1'b0;
  wire  en = 1'b1;
endinterface

module ff (input logic clk, rst_n, output logic q);
  always_ff @(posedge clk or negedge rst_n)
    if (!rst_n) q <= 1'b0; else q <= 1'b1;
endmodule

module count (input wire [3:0] v, output int p = 0, n = 0, e = 0, l = 0);
  always @(posedge v) p++;
  always @(negedge v) n++;
  always @(edge v) e++;
  always @(v) l++;
endmodule

module ifcount (zif i, output int n = 0);
  always @(negedge i.rst_n) n += 1;
  always @(posedge i.en) n += 10;
endmodule

module zeroedge1;
  logic       clk = 1'b0, rst_n = 1'b0, zero = 1'b0, q;
  logic [3:0] a = 4'b0110;
  logic       same = 1'b1, comb, first, va;
  wire        w = 1'b1, g;
  tri1        pull;
  int         p[4], n[4], e[4], l[4];
  int         errors = 0, nc = 0, ncb = 0, nw = 0, ng = 0, npull = 0;
  int         nsame = 0, nva = 0, ni = 0, nj = 0, nif, runs = 0;
  int         vi, vj;

  assign va = rst_n;
  assign vi = 5;
  assign vj = 0;      // Same as the default value
  not (g, zero);

  zif     i ();
  ff      u (.clk(clk), .rst_n(rst_n), .q(q));
  count   c0 (a, p[0], n[0], e[0], l[0]);
  count   c1 (4'b1, p[1], n[1], e[1], l[1]);
  count   c2 (4'bxxxx, p[2], n[2], e[2], l[2]);
  count   c3 (4'bzzz1, p[3], n[3], e[3], l[3]);
  ifcount c4 (i, nif);

  always @(negedge comb) ncb++;
  always_comb begin
    comb = zero;
    runs++;
  end
  always @(negedge comb) nc++;

  always @(posedge w) nw++;
  always @(posedge g) ng++;
  always @(posedge pull) npull++;
  always @(posedge same) nsame++;
  always @(negedge va) nva++;
  always @(vi) ni++;
  always @(vj) nj++;

  initial first = comb;

  task check(input int line, got, want);
    if (got !== want) begin
      $display("FAILED line %0d: %0d /= %0d", line, got, want);
      errors++;
    end
  endtask

  initial begin
    #1;
    check(`__LINE__, q, 0);
    check(`__LINE__, p[0] * 1000 + n[0] * 100 + e[0] * 10 + l[0], 111);
    check(`__LINE__, p[1] * 1000 + n[1] * 100 + e[1] * 10 + l[1], 1011);
    check(`__LINE__, p[2] * 1000 + n[2] * 100 + e[2] * 10 + l[2], 0);
    check(`__LINE__, p[3] * 1000 + n[3] * 100 + e[3] * 10 + l[3], 1011);
    check(`__LINE__, nif, 10);    // No event for a variable with an initial value
    check(`__LINE__, ncb, 1);
    check(`__LINE__, nc, 1);
    check(`__LINE__, runs, 1);
    check(`__LINE__, first === 1'bx, 1);
    check(`__LINE__, nw, 1);
    check(`__LINE__, ng, 1);
    check(`__LINE__, npull, 1);
    check(`__LINE__, nsame, 0);
    check(`__LINE__, nva, 1);
    check(`__LINE__, ni, 1);
    check(`__LINE__, nj, 0);
    // From 2 to 3 is a positive edge, from 3 to 1 none
    a = 4'b0011; #1 a = 4'b0001; #1;
    check(`__LINE__, p[0] * 1000 + n[0] * 100 + e[0] * 10 + l[0], 1123);
    if (errors == 0) $display("PASSED");
    $finish;
  end
endmodule
