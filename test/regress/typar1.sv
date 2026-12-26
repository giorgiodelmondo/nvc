// Type parameters of modules, 1800-2023 section 6.20.3
package typar1_pkg;
  typedef struct packed { logic [3:0] id; logic [7:0] data; logic valid; } req_t;
  typedef struct packed { logic ready; logic [1:0] code; } rsp_t;
endpackage

module inv #(parameter type d_t = logic, parameter int N = 1)
            (input d_t a, output d_t y);
  assign y = ~a;
endmodule

module arb #(parameter type req_t = logic, parameter type rsp_t = logic)
            (input logic clk, input req_t [1:0] req_i, output rsp_t [1:0] rsp_o,
             output req_t req_o, input rsp_t rsp_i);
  logic own;
  assign own = !req_i[0].valid && req_i[1].valid;
  always_comb begin
    req_o = req_i[own];
    if (!own)
      req_o.data = req_o.data + 8'd1;
  end
  always_comb
    for (int i = 0; i < 2; i++) begin
      rsp_o[i] = rsp_i;
      if (own != 1'(i)) begin
        rsp_o[i].ready = 1'b0;
        rsp_o[i].code = '0;
      end
    end
endmodule

module pipe #(type T = logic [7:0], int DEPTH = 2, localparam type arr_t = T [1:0])
             (input logic clk, input T d, output T q);
  T regs [DEPTH];
  arr_t last;
  localparam int W = $bits(T);
  function automatic T same(input T v);
    T r;
    r = v;
    return r;
  endfunction
  always_ff @(posedge clk) begin
    regs[0] <= same(d);
    for (int i = 1; i < DEPTH; i++)
      regs[i] <= regs[i - 1];
    last <= {last[0], d};
  end
  assign q = regs[DEPTH - 1];
endmodule

module wrap #(parameter type T = logic) (input logic clk, input T d, output T q);
  // The type is passed on
  pipe #(.T(T), .DEPTH(1)) u (.clk(clk), .d(d), .q(q));
endmodule

module typar1;
  import typar1_pkg::*;
  typedef logic [7:0] b_t;

  b_t a, y;
  logic z;
  inv #(.d_t(b_t)) u0 (.a(a), .y(y));
  inv u1 (.a(a[0]), .y(z));
  wire [15:0] v;
  inv #(logic [15:0], 3) u2 (.a({a, a}), .y(v));

  logic clk = 0;
  req_t [1:0] req;
  req_t sel, sel_q, sel_w;
  rsp_t [1:0] rsp;
  rsp_t r;
  arb #(.req_t(req_t), .rsp_t(rsp_t)) u3
    (.clk(clk), .req_i(req), .rsp_o(rsp), .req_o(sel), .rsp_i(r));

  pipe #(.T(req_t)) u4 (.clk(clk), .d(sel), .q(sel_q));
  wrap #(typar1_pkg::req_t) u5 (.clk(clk), .d(sel), .q(sel_w));
  b_t bq;
  pipe u6 (.clk(clk), .d(a), .q(bq));

  int errors = 0;
  task check(input logic ok, input int n);
    if (ok !== 1'b1) begin
      $display("FAILED %0d", n);
      errors++;
    end
  endtask

  initial begin
    a = 8'h0f;
    r = '{ready: 1'b1, code: 2'd2};
    req[0] = '{id: 4'd1, data: 8'h10, valid: 1'b0};
    req[1] = '{id: 4'd2, data: 8'h20, valid: 1'b1};
    #1;
    check(y === 8'hf0, 1);
    check(z === 1'b0, 2);
    check(v === 16'hf0f0, 3);
    check(sel === req[1], 4);
    check(rsp[1] === 3'b110 && rsp[0] === 3'b000, 5);
    req[0].valid = 1'b1;
    #1;
    check(sel.id === 4'd1 && sel.data === 8'h11, 6);
    check(rsp[0] === 3'b110 && rsp[1] === 3'b000, 7);
    #1 clk = 1;
    #1 clk = 0;
    check(sel_w === sel, 8);
    #1 clk = 1;
    #1 clk = 0;
    check(sel_q === sel && bq === 8'h0f, 9);
    check(u4.W == 13 && u6.W == 8 && $bits(u5.u.last) == 26, 10);
    if (errors == 0)
      $display("PASSED");
    $finish;
  end
endmodule
