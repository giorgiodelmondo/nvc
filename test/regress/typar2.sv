// Assignment patterns, casts and types built from a type parameter
package typar2_pkg;
  typedef enum logic [1:0] { IDLE, RUN, STOP } st_t;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
  typedef struct packed { pair_t p; st_t st; logic v; } deep_t;
endpackage

module build #(parameter type T = logic, parameter type E = logic [1:0],
               parameter type P = logic)
              (input logic [3:0] a, input logic sel, output T o, output T c,
               output logic [7:0] w, output P [1:0] pp);
  typedef struct packed { T data; logic par; } ext_t;
  ext_t e;
  T local_v;
  always_comb begin
    local_v = '{p: '{hi: a, lo: 4'd3}, st: E'(2), v: 1'b1};
    e = '{data: local_v, par: ^a};
    e.data.p.lo = 4'd7;
    if (sel)
      e.data.p = '{lo: 4'd1, hi: 4'd2};
    o = e.data;
  end
  assign c = T'(11'd5);
  assign w = 8'($bits(ext_t)) + 8'($bits(E));
  assign pp = '{'{hi: a, lo: 4'd0}, '{hi: 4'd9, lo: a}};
endmodule

module def #(parameter W = 4, parameter type T = logic signed [W-1:0]) (output int y);
  T x;
  initial begin
    x = -1;
    y = x;
  end
endmodule

module typar2;
  import typar2_pkg::*;
  logic [3:0] a;
  logic sel;
  deep_t o, c;
  logic [7:0] w;
  pair_t [1:0] pp;
  int y0, y1, y2;
  build #(.T(deep_t), .E(st_t), .P(pair_t)) u
    (.a(a), .sel(sel), .o(o), .c(c), .w(w), .pp(pp));
  def d0 (y0);
  def #(.W(9)) d1 (y1);
  def #(.T(byte unsigned)) d2 (y2);

  // In a generate loop
  wire [2:0] eq;
  for (genvar i = 1; i <= 3; i++) begin : g
    int n;
    def #(.T(logic [i-1:0])) d (n);
    assign eq[i-1] = n == (1 << i) - 1;
  end

  initial begin
    a = 4'd6;
    sel = 0;
    #1;
    if (o !== {4'd6, 4'd7, 2'd2, 1'b1}) $display("FAILED 1 %b", o);
    sel = 1;
    #1;
    if (o !== {4'd2, 4'd1, 2'd2, 1'b1}) $display("FAILED 2 %b", o);
    else if (c !== 11'd5) $display("FAILED 3 %b", c);
    else if (w !== 8'd14) $display("FAILED 4 %0d", w);
    else if (pp !== 16'h6096) $display("FAILED 5 %h", pp);
    else if (y0 != -1 || y1 != -1 || y2 != 255) $display("FAILED 6 %0d %0d %0d", y0, y1, y2);
    else if (eq !== 3'b111) $display("FAILED 7 %b", eq);
    else $display("PASSED");
    $finish;
  end
endmodule
