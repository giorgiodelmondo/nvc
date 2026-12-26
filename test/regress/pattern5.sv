// Assignment patterns as operands of ?:, the type is given by the context
package pattern5_pkg;
  typedef struct packed { logic [7:0] pg; logic [2:0] ty; } p_t;
  typedef struct packed { p_t p; logic v; } n_t;
endpackage

module sel #(parameter type T = logic, parameter type E = logic)
            (input logic s, input E b, output T [1:0] y, output E z);
  always_comb begin
    y = '0;
    y[1] = s ? '{p: b, v: 1'b1} : '0;
    z = !s ? b : '{pg: 8'd7, ty: 3'd1};
  end
endmodule

module pattern5;
  import pattern5_pkg::*;
  p_t b, y, c, d, e, q;
  n_t n;
  logic s, t, clk = 0;
  always_comb y = s ? '{pg: 8'd9, ty: 3'd6} : b;
  assign c = s ? b : t ? '{8'd1, 3'd2} : '{default: '0};
  assign d = (s ? ('{pg: b.pg + 8'd1, ty: 3'd3}) : (b));
  always_comb
    if (s && t) n = (t) ? '{p: '{pg: 8'd4, ty: 3'd4}, v: s} : '0;
    else n = s ? '{p: (t ? b : '{8'd5, 3'd5}), v: 1'b0} : '{p: b, v: 1'b1};
  always_ff @(posedge clk) q <= t ? '{pg: 8'haa, ty: 3'd7} : q;
  p_t init = 1 ? '{8'd3, 3'd3} : '0;
  localparam p_t K = 0 ? '0 : '{pg: 8'd33, ty: 3'd1};
  n_t [1:0] gy;
  p_t gz;
  sel #(.T(n_t), .E(p_t)) u (.s(s), .b(b), .y(gy), .z(gz));

  function automatic p_t f(input logic x);
    return x ? '{pg: 8'd8, ty: 3'd0} : p_t'(11'd1);
  endfunction

  int errors = 0;
  task check(input logic ok, input int n);
    if (ok !== 1'b1) begin
      $display("FAILED %0d", n);
      errors++;
    end
  endtask

  initial begin
    b = '{pg: 8'd1, ty: 3'd2};
    s = 1; t = 0;
    #1;
    check(y === {8'd9, 3'd6} && c === b && d === {8'd2, 3'd3}, 1);
    check(n === {8'd5, 3'd5, 1'b0}, 2);
    check(gy === {b, 1'b1, 12'd0} && gz === {8'd7, 3'd1}, 3);
    t = 1;
    #1;
    check(n === {8'd4, 3'd4, 1'b1}, 4);
    clk = 1;
    #1;
    check(q === {8'haa, 3'd7}, 5);
    s = 0;
    #1;
    check(y === b && c === {8'd1, 3'd2} && d === b && n === {b, 1'b1}, 6);
    check(gy === 24'd0 && gz === b, 7);
    t = 0;
    #1;
    check(c === 11'd0, 8);
    check(init === {8'd3, 3'd3} && K === {8'd33, 3'd1}, 9);
    check(f(1) === {8'd8, 3'd0} && f(0) === 11'd1, 10);
    // Merge of the operands when the condition is unknown
    b = '{pg: 8'd9, ty: 3'd5};
    s = 1'bx;
    #1;
    check(y === {8'd9, 3'b1xx}, 11);
    e = s === 1'bx ? '{pg: 8'd1, ty: 3'd1} : '0;
    check(e === {8'd1, 3'd1}, 12);
    if (errors == 0)
      $display("PASSED");
    $finish;
  end
endmodule
