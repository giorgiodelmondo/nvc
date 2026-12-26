// Procedures and assignments which drive different parts of a variable, see
// 1800-2023 section 9.2.2.2 and 11.5.3
module leaf (input logic i, output logic o, output logic [3:0] p);
  always_comb begin o = i; p = {4{i}}; end
endmodule
module vdriver1;
  parameter N = 4;
  logic [7:0] a; logic clk = 0;
  logic [3:0] m [0:3];
  typedef struct packed { logic [3:0] x; logic [1:0][1:0] y; } st;
  st s; logic [0:7] u; int k; logic [3:0] arr [2]; logic sh;
  always_comb a[3:0] = 1;
  always_comb a[4] = 1;
  always_comb a[7 -: 2] = 3;
  assign a[5] = 0;
  assign s.x = 5;
  always_comb s.y[0] = 2;
  always_comb s.y[1][0] = 1;
  assign s.y[1][1] = 0;
  always_comb u[0 +: 4] = 4'b1010;
  always_ff @(posedge clk) u[4:7] <= 4'b0110;
  for (genvar i = 0; i < N; i++) begin : g
    logic t, q;
    logic [3:0] l;
    always_comb t = i[0];
    always_ff @(posedge clk) m[i] <= {3'b0, t};
    leaf v (.i(t), .o(q), .p(l));
  end
  if (N == 4) begin : c1  assign sh = 1; end
  else begin : c2 assign sh = 0; end
  leaf w0 (1'b1, , arr[0]);
  leaf w1 (1'b0, , arr[1]);
  always @(posedge clk) k = 1;
  initial k = 0;
  always_ff @(posedge clk) begin automatic int z = 0; for (int i = 0; i < 2; i++) z += i; end
  // The bounds are constant expressions
  function automatic int off(int i);
    return i * 4;
  endfunction
  logic [N*4-1:0] e1, e2, e3; logic [N-1:0] e4;
  for (genvar i = 0; i < N; i++) begin : h
    localparam L = i * 4;
    always_ff @(posedge clk) e1[L +: 4] <= i;
    always_ff @(posedge clk) e2[4*i+3 -: 4] <= i;
    always_ff @(posedge clk) e3[off(i) + 3 : off(i)] <= i;
  end
  for (genvar i = 1; i < N; i++)
    always_comb e4[i-1] = i[0];
  always_comb e4[N-1] = 1;
  initial begin
    #1 clk = 1;
    #1;
    $display("%b %b %b %h %h %h", a, s, u, m[1], arr[0], arr[1]);
    if (a === 8'b11010001 && s === 8'h56 && u === 8'b10100110
        && m[0] === 0 && m[1] === 1 && m[2] === 0 && m[3] === 1
        && arr[0] === 15 && arr[1] === 0 && sh === 1 && k === 1
        && e1 === 16'h3210 && e2 === 16'h3210 && e3 === 16'h3210
        && e4 === 4'b1101)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
