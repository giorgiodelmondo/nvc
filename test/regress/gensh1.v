// Generate blocks in several instances of the same module
module leaf #(parameter W = 1, parameter K = 0)
             (input clk, input [W-1:0] d, output reg [W-1:0] q);
  integer edges = 0;
  always @(posedge clk) begin
    q <= d + K;
    edges = edges + 1;
  end
endmodule

module tile #(parameter N = 2, parameter ID = 0)
             (input clk, input [7:0] d, output [8*N-1:0] q, output [7:0] s);
  genvar i, j;
  generate
    for (i = 0; i < N; i = i + 1) begin : row
      reg [7:0] own;
      wire [7:0] w;
      always @(posedge clk) own <= d ^ i;
      if (i % 2) begin : odd
        leaf #(8, 3) l (clk, own, w);
      end
      else begin : even
        leaf #(8, 5) l (clk, own, w);
      end
      for (j = 0; j < 2; j = j + 1) begin : half
        reg [3:0] h;
        always @* h = w[j * 4 +: 4] + ID;
        assign q[i * 8 + j * 4 +: 4] = h;
      end
    end
    if (N > 2) begin : large_n
      reg [7:0] sum = 0;
      always @(posedge clk) sum <= sum + d;
      assign s = sum;
    end
    else begin : little
      assign s = ~d;
    end
    if (N > 100) begin : never
      assign s = 0;
    end
  endgenerate
endmodule

module gensh1;
  reg clk = 0;
  reg [7:0] d [0:3];
  wire [31:0] q0, q1, q3;
  wire [15:0] q2;
  wire [7:0] s [0:3];

  tile #(4)    t0 (clk, d[0], q0, s[0]);
  tile #(4)    t1 (clk, d[1], q1, s[1]);
  tile #(2)    t2 (clk, d[2], q2, s[2]);
  tile #(4, 1) t3 (clk, d[3], q3, s[3]);

  function [31:0] want(input [7:0] v, input integer id);
    integer i;
    reg [7:0] t;
    begin
      for (i = 0; i < 4; i = i + 1) begin
        t = (v ^ i) + ((i % 2) ? 3 : 5);
        want[i * 8 +: 4] = t[3:0] + id;
        want[i * 8 + 4 +: 4] = t[7:4] + id;
      end
    end
  endfunction

  integer n, fails = 0;
  reg [7:0] v;

  initial begin
    for (n = 0; n < 4; n = n + 1) d[n] = n * 77;
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    if (q0 !== want(d[0], 0)) fails = fails + 1;
    if (q1 !== want(d[1], 0)) fails = fails + 1;
    v = d[2];
    if (q2 !== (want(v, 0) & 32'hffff)) fails = fails + 1;
    if (q3 !== want(d[3], 1)) fails = fails + 1;
    if (s[0] !== 0 || s[1] !== 8'd231 || s[2] !== ~d[2]) fails = fails + 1;
    v = d[3] * 3;
    if (s[3] !== v) fails = fails + 1;

    // Names into the shared blocks
    t1.row[3].own = 8'h55;
    t1.row[2].half[1].h = 4'h9;
    if (t0.row[3].own !== (d[0] ^ 3)) fails = fails + 1;
    if (t1.row[3].own !== 8'h55) fails = fails + 1;
    #1 if (q1[23:20] !== 4'h9) fails = fails + 1;
    if (q0 !== want(d[0], 0)) fails = fails + 1;
    if (t1.row[1].odd.l.edges !== 3) fails = fails + 1;
    if (t0.row[0].even.l.edges + t3.row[2].even.l.edges !== 6)
      fails = fails + 1;

    if (fails) $display("FAILED %0d", fails);
    else $display("PASSED");
  end
endmodule
