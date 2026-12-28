// Three state gates with unknown and high-impedance inputs
module gate4;
  logic d, c;
  wire  b0, b1, n0, n1;
  int   errors = 0;
  // Rows for the control 0, 1, x and z and columns for the data
  localparam logic [0:3] V = 4'b01xz;
  localparam logic [0:15] BUF1 = 16'bzzzz_01xx_xxxx_xxxx;
  localparam logic [0:15] BUF0 = 16'b01xx_zzzz_xxxx_xxxx;
  localparam logic [0:15] NOT1 = 16'bzzzz_10xx_xxxx_xxxx;
  localparam logic [0:15] NOT0 = 16'b10xx_zzzz_xxxx_xxxx;

  bufif0 (b0, d, c);
  bufif1 (b1, d, c);
  notif0 (n0, d, c);
  notif1 (n1, d, c);

  initial begin
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++) begin
        c = V[i];
        d = V[j];
        #1;
        if ({b0, b1, n0, n1}
            !== {BUF0[4*i+j], BUF1[4*i+j], NOT0[4*i+j], NOT1[4*i+j]}) begin
          $display("FAILED c=%b d=%b: %b", c, d, {b0, b1, n0, n1});
          errors++;
        end
      end
    if (errors == 0) $display("PASSED");
    $finish;
  end
endmodule
