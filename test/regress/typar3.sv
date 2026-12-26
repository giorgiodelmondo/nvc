// Type parameters declared in the body, default instances, hierarchical names
module fifo (clk, d, q, n);
  parameter DEPTH = 2;
  parameter type T = logic [3:0];
  parameter type U = T [1:0], V = int;
  localparam type W = struct packed { T t; logic x; };
  input logic clk;
  input T d;
  output T q;
  output V n;
  U hist;
  W w;
  T mem [0:DEPTH-1];
  initial n = 0;
  always @(posedge clk) begin
    mem[n % DEPTH] <= d;
    hist <= '{hist[0], d};
    w <= '{t: d, x: ~w.x};
    n <= n + 1;
  end
  initial w = '0;
  assign q = mem[0];
endmodule

module typar3 #(parameter type TOP_T = logic [5:0], parameter int N = 3);
  logic clk = 0;
  TOP_T d, q0;
  logic [3:0] q1;
  int n0, n1;
  byte n2;
  logic [9:0] q2;
  typedef enum logic [2:0] { A = 3'd1, B = 3'd4 } en_t;
  en_t ed, eq;
  int n3;
  fifo #(.T(TOP_T)) f0 (clk, d, q0, n0);
  fifo f1 (clk, d[3:0], q1, n1);
  fifo #(1, logic [9:0], logic [1:0][15:0], byte) f2 (clk, 10'h2a5, q2, n2);
  fifo #(.T(en_t), .DEPTH(N)) f3 (clk, ed, eq, n3);

  // The same types share one body, different types do not
  fifo #(.T(TOP_T)) f4 (.clk(clk), .d(d), .q(), .n());

  initial begin
    d = 6'h2b;
    ed = B;
    repeat (3) begin
      #1 clk = 1;
      #1 clk = 0;
    end
    #1;
    if (q0 !== 6'h2b || q1 !== 4'hb || q2 !== 10'h2a5 || eq !== B)
      $display("FAILED 1 %h %h %h %h", q0, q1, q2, eq);
    else if (n0 != 3 || n1 != 3 || n2 != 3 || n3 != 3)
      $display("FAILED 2");
    else if ($bits(f0.hist) != 12 || $bits(f1.w) != 5 || $bits(f2.hist) != 32
             || $bits(f3.w) != 4)
      $display("FAILED 3 %0d %0d %0d", $bits(f0.hist), $bits(f1.w), $bits(f2.hist));
    else if (f4.hist !== 12'haeb || f4.w !== 7'b1010111)
      $display("FAILED 4 %h %b", f4.hist, f4.w);
    else
      $display("PASSED");
    $finish;
  end
endmodule
