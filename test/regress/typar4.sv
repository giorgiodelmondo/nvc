// Values of type parameters used in many places of a module
package typar4_pkg;
  typedef struct packed { logic v; logic [6:0] k; } inner_t;
  typedef struct packed { inner_t [1:0] in; logic [3:0] tag; } outer_t;
endpackage

module deep #(parameter type T = logic, parameter type S = T, parameter int N = 2)
             (input logic clk, input T [N-1:0] d, output T [N-1:0] q, output S s,
              output logic any, output logic [7:0] cnt);
  T [N-1:0] r;
  logic [N-1:0] hit;
  for (genvar i = 0; i < N; i++) begin : g
    T t;
    assign t = d[i];
    assign hit[i] = t.in[1].v & d[i].in[0].v;
    always_ff @(posedge clk)
      if (hit[i]) begin
        r[i] <= t;
        r[i].in[0].k <= d[i].in[1].k + 7'd1;
      end
      else
        r[i].tag <= '0;
  end
  assign any = |hit;
  assign q = r;

  function automatic logic [7:0] f(input T x);
    case (x.tag)
      4'd1: return 8'(x.in[0].k);
      4'd2: begin
        T y = x;
        y.in[1].k[3:0] = 4'hf;
        return {1'b0, y.in[1].k};
      end
      default: return '1;
    endcase
  endfunction
  assign cnt = f(d[0]);
  always_comb begin
    s = '0;
    if (any)
      s = '{tag: d[1].tag, default: '0};
  end
endmodule

module typar4;
  import typar4_pkg::*;
  logic clk = 0;
  outer_t [1:0] d, q;
  outer_t s;
  logic any;
  logic [7:0] cnt;
  deep #(.T(outer_t)) u (.*);
  int errors = 0;
  initial begin
    d = '0;
    #1;
    if (any !== 0 || cnt !== 8'hff || s !== '0) begin errors++; $display("FAILED 1"); end
    d[0].in[0] = '{v: 1'b1, k: 7'h12};
    d[0].in[1] = '{v: 1'b1, k: 7'h30};
    d[0].tag = 4'd1;
    d[1].tag = 4'd9;
    #1;
    if (any !== 1 || cnt !== 8'h12 || s !== 20'h00009) begin errors++; $display("FAILED 2 %b %h %h", any, cnt, s); end
    d[0].tag = 4'd2;
    #1 clk = 1;
    #1;
    if (cnt !== 8'h3f) begin errors++; $display("FAILED 3 %h", cnt); end
    if (q[0].in[0].k !== 7'h31 || q[0].in[1] !== 8'hb0 || q[0].tag !== 2 || q[1].tag !== 0) begin
      errors++; $display("FAILED 4 %h", q);
    end
    if (errors == 0) $display("PASSED");
    $finish;
  end
endmodule
