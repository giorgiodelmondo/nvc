// Only the branch that is taken is elaborated and the choice may be
// different in each instance
module leaf #(parameter int N = 4) (input logic [7:0] a, output logic [7:0] y);
  if (N == 0) begin : g_off
    assign y = 8'd1;
  end
  else if (16 / N > 8) begin : g_one
    assign y = 8'd2;
  end
  else begin : g_on
    localparam int W = $clog2(N);
    logic [7:0] m [N];
    logic [W-1:0] idx;
    assign idx = W'(a);
    assign m[0] = 8'(idx) + 8'd100;
    assign y = m[0];
  end

  case (N)   // Without the generate keyword
    0, 1: begin : g_a wire [3:0] k = 4'd1; end
    4: begin : g_b wire [3:0] k = 4'd2; end
    default: begin : g_c wire [3:0] k = 4'd3; end
  endcase
endmodule

module other #(parameter int N = 0) (output logic [7:0] y);
  if (N == 0)
    assign y = 8'd10;
  else
    assign y = 8'd20;   // Does not depend on any parameter
endmodule

module genif1;
  wire [7:0] y0, y1, y4, y8, z0, z1, z2;
  leaf #(.N(0)) u0 (.a(8'd7), .y(y0));
  leaf #(.N(1)) u1 (.a(8'd7), .y(y1));
  leaf #(.N(4)) u4 (.a(8'd7), .y(y4));
  leaf #(.N(8)) u8 (.a(8'd15), .y(y8));
  other #(.N(0)) o0 (z0);
  other #(.N(1)) o1 (z1);
  other #(.N(0)) o2 (z2);
  initial begin
    #1;
    if (y0 === 1 && y1 === 2 && y4 === 103 && y8 === 107 && z0 === 10
        && z1 === 20 && z2 === 10 && u0.g_a.k === 1 && u4.g_b.k === 2
        && u8.g_c.k === 3)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d", y0, y1, y4,
               y8, z0, z1, z2, u0.g_a.k, u4.g_b.k, u8.g_c.k);
    $finish;
  end
endmodule
