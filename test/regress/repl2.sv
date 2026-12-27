// Replication with all states and many sizes
module repl2_sub #(parameter int W = 1, parameter int R = 1);
  logic [W-1:0]   part;
  logic [W*R-1:0] got, want;
  logic [W*R+7:0] wide;
  logic signed [W-1:0] neg;
  int errors = 0;

  initial begin
    for (int t = 0; t < 6; t++) begin
      case (t)
        0: part = '0;
        1: part = '1;
        2: part = 'x;
        3: part = 'z;
        default:
          for (int i = 0; i < W; i++)
            part[i] = ((i * 7 + t) % 5 == 0) ? 1'bx : ((i * 3 + t) % 7 == 0)
                    ? 1'bz : (i * 11 + t) >> 1;
      endcase
      for (int i = 0; i < R; i++) want[i*W+:W] = part;
      neg = part;

      got = {R{part}};
      if (got !== want) begin
        $display("FAILED %0d x %0d: %b %b", R, W, got, want);
        errors++;
      end
      wide = {R{neg}};                   // Never sign extended
      if (wide !== {8'h00, want}) begin
        $display("FAILED %0d x %0d signed: %b %b", R, W, wide, want);
        errors++;
      end
      if (W > 1) begin
        got = {R{part[W-1:W/2], part[W/2-1+(W==1):0]}};
        if (got !== want) begin
          $display("FAILED %0d x %0d parts: %b %b", R, W, got, want);
          errors++;
        end
      end
      wide = {4'ha, {R{part}}, 4'h5};
      if (wide !== {4'ha, want, 4'h5}) begin
        $display("FAILED %0d x %0d nested: %b %b", R, W, wide, want);
        errors++;
      end
    end
  end
endmodule

module repl2;
  localparam int NW = 9, NR = 9;
  int errors [NW][NR];

  for (genvar i = 0; i < NW; i++) begin : w
    localparam int W = i < 5 ? i + 1 : (i == 5 ? 31 : i == 6 ? 64 : i == 7 ? 65 : 130);
    for (genvar j = 0; j < NR; j++) begin : r
      localparam int R = j < 5 ? j + 1 : (j == 5 ? 13 : j == 6 ? 32 : j == 7 ? 64 : 67);
      repl2_sub #(W, R) u ();
      initial #1 errors[i][j] = u.errors;
    end
  end

  // Must not take time that grows with the square of the width
  logic clk = 0;
  logic [16383:0] big;
  always @(posedge clk) big <= {8192{2'b01}};

  int total = 0;
  initial begin
    repeat (1000) #1 clk = ~clk;
    if (big[1:0] !== 2'b01 || big[16383:16382] !== 2'b01 || ^big !== 0) total++;
    foreach (errors[i, j]) total += errors[i][j];
    if (total == 0) $display("PASSED");
  end
endmodule
