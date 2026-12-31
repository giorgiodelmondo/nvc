// More than 65535 values in one procedure: every branch needs its own
`define R4(x)  x x x x
`define R16(x) `R4(`R4(x))
`define R64(x) `R4(`R16(x))
`define R4K(x) `R64(`R64(x))

module bigproc1;
  parameter CHECK = 32'h6b5ad6c6;
  reg [31:0] a = 1, b = 3, c = 0;
  integer    i;

  initial begin
    for (i = 0; i < 3; i = i + 1) begin
      `R4K(if (a[0] ^ c[3]) c = c + (a ^ b); else c = (c << 1) - a;)
      a = a * 5 + i;
    end
    $display("%h", c);
    if (c === CHECK) $display("PASSED");
    else $display("FAILED");
  end
endmodule
