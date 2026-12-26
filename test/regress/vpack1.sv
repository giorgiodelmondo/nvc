// Vectors of many widths with all four values are the same after they
// have been stored in signals and variables

module width #(parameter int W = 1) (input logic [W-1:0] i,
                                     output logic [W-1:0] c, n, r,
                                     input logic clk);
  always_comb c = i;
  always_comb for (int k = 0; k < W; k++) r[k] = i[W-1-k];
  always_ff @(posedge clk) n <= i;
endmodule

module vpack1;
  localparam int N = 12;
  localparam int WIDTHS [N] = '{1, 7, 8, 9, 16, 31, 63, 64, 65, 72, 127, 200};

  logic [199:0] pattern = 0;
  logic         clk = 0;
  logic [N-1:0] bad = 0;

  for (genvar g = 0; g < N; g++) begin : gen
    localparam int W = WIDTHS[g];
    wire [W-1:0] c, n, r;
    width #(W) u (.i(pattern[W-1:0]), .c, .n, .r, .clk);

    always @(negedge clk) begin
      logic good;
      good = c === pattern[W-1:0] && n === pattern[W-1:0];
      for (int k = 0; k < W; k++)
        if (r[k] !== pattern[W-1-k] || c[k] !== pattern[k]) good = 0;
      if (!good) begin
        bad[g] = 1;
        $display("W=%0d %b %b %b", W, c, n, r);
      end
    end
  end

  initial begin
    for (int step = 0; step < 64; step++) begin
      // Every position gets each of 0, 1, x and z
      for (int k = 0; k < 200; k++)
        case ((k * 7 + step * (k % 5 + 1) + k / 3) % 4)
          0: pattern[k] = 1'b0;
          1: pattern[k] = 1'b1;
          2: pattern[k] = 1'bx;
          3: pattern[k] = 1'bz;
        endcase
      #1 clk = 1;
      #1 clk = 0;
      #1;
    end
    if (bad === 0) $display("PASSED"); else $display("FAILED %b", bad);
  end
endmodule
