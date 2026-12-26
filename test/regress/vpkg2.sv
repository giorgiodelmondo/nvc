// Package names and $unit declarations in every kind of item
package types_pkg;
  localparam W = 8;
  typedef logic signed [W-1:0] sbyte_t;
  typedef enum logic [2:0] { A, B, C = 5 } en_t;
  typedef struct packed { sbyte_t [1:0] v; en_t e; } st_t;
  localparam st_t INIT = '{v: '{-8'sd1, 8'sd2}, e: C};
  localparam logic [7:0] TABLE [0:3] = '{8'h11, 8'h22, 8'h33, 8'h44};
  function automatic en_t next_en(en_t x);
    case (x)
      A: return B;
      B: return C;
      default: return A;
    endcase
  endfunction
  function automatic int popcount(input logic [31:0] v);
    popcount = 0;
    for (int i = 0; i < 32; i++)
      if (v[i]) popcount++;
  endfunction
  // Not a constant function but does not use any object in the package
  function automatic void show(input int x);
    $display("show %0d", x);
  endfunction
endpackage

typedef logic [15:0] unit_t;
localparam UNIT_C = 7;
parameter UNIT_P = UNIT_C * 2;
function automatic unit_t unit_fn(input unit_t x);
  return unit_g(x) + UNIT_P;
endfunction
function automatic unit_t unit_g(input unit_t x);
  return x << 1;
endfunction
task automatic unit_task(input int x, output int y);
  y = x + unit_fn(1);
endtask

module leaf #(parameter types_pkg::en_t INIT = types_pkg::B,
              parameter unit_t K = 3)
  (input clk, input types_pkg::sbyte_t [1:0] a,
   output types_pkg::st_t o, output unit_t k);
  import types_pkg::*;
  en_t state = INIT;     // The parameter hides types_pkg::INIT
  always_ff @(posedge clk) state <= next_en(state);
  always_comb begin
    o = types_pkg::INIT;
    case (state)
      types_pkg::A: o.v = a;
      types_pkg::B: o.v[0] = a[1];
      C: ;
      default: o = 'x;
    endcase
    o.e = state;
  end
  assign k = unit_fn(K);
endmodule

// The body names the ports which have an imported type
module oldstyle (d, q);
  import types_pkg::sbyte_t;
  input sbyte_t d;
  output sbyte_t q;
  assign q = -d;
endmodule

module consts (input [7:0] W, output [7:0] o);
  assign o = W;
endmodule

module gen_leaf import types_pkg::popcount; #(parameter int N = 1)
  (output [31:0] o);
  localparam int P = popcount(N);
  assign o = P;
endmodule

module vpkg2;
  int errors = 0;
  logic clk = 0;
  types_pkg::sbyte_t [1:0] a = {8'sd7, -8'sd3};
  types_pkg::st_t o;
  unit_t k;
  leaf #(.K(10)) u (.*);

  types_pkg::sbyte_t d = 5, q;
  oldstyle u2 (d, q);

  wire [7:0] cw;
  if (1) begin : g
    import types_pkg::*;
    consts u3 (.o(cw), .*);      // W is imported from types_pkg
  end

  for (genvar i = 0; i < types_pkg::W; i = i + 4) begin : gg
    wire [31:0] o;
    gen_leaf #(.N(i * 3 + 1)) u4 (o);
  end

  logic [types_pkg::W*2-1:0] wide = '1;
  int x;

  task check(input int line, input logic [63:0] got, want);
    if (got !== want) begin
      $display("line %0d: got %h expected %h", line, got, want);
      errors = errors + 1;
    end
  endtask

  function automatic types_pkg::sbyte_t neg(types_pkg::sbyte_t v);
    types_pkg::sbyte_t t = v;
    return -t;
  endfunction

  initial begin
    #1;
    check(`__LINE__, o, {8'hff, 8'h07, 3'd1});
    check(`__LINE__, k, 34);
    check(`__LINE__, q, 64'hffff_ffff_ffff_fffb);
    check(`__LINE__, cw, 8);
    check(`__LINE__, gg[0].o, 1);
    check(`__LINE__, gg[4].o, 3);
    check(`__LINE__, $bits(wide), 16);
    clk = 1; #1 clk = 0; #1;
    check(`__LINE__, o, {16'hff02, 3'd5});
    clk = 1; #1 clk = 0; #1;
    check(`__LINE__, o, {16'h07fd, 3'd0});
    begin : blk
      import types_pkg::*;
      typedef sbyte_t loc_t;
      loc_t s = -1;
      check(`__LINE__, s >>> 1, 64'hffff_ffff_ffff_ffff);
      for (int i = 0; i < 4; i++) x += TABLE[2];
    end
    check(`__LINE__, x, 8'h33 * 4);
    check(`__LINE__, types_pkg::TABLE[3], 8'h44);
    check(`__LINE__, neg(5), 64'hffff_ffff_ffff_fffb);
    check(`__LINE__, types_pkg::popcount(8'hf1), 5);
    unit_task(3, x);
    check(`__LINE__, x, 19);
    types_pkg::show(x);
    check(`__LINE__, types_pkg::INIT.v[1], 64'hffff_ffff_ffff_ffff);
    for (types_pkg::sbyte_t i = 0; i < 3; i++) x = i;
    check(`__LINE__, x, 2);
    if (types_pkg::next_en(types_pkg::A) == types_pkg::B)
      x = types_pkg::sbyte_t'(16'h01ff);
    check(`__LINE__, x, 64'hffff_ffff_ffff_ffff);
    if (errors == 0) $display("PASSED"); else $display("FAILED %0d", errors);
  end
endmodule
