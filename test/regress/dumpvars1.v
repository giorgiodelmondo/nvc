// Value change dump written by $dumpvars
`timescale 1ns/100ps
module leaf(input clk, input [3:0] d, output reg [3:0] q);
  real r = 0.25; integer n = 3;
  always @(posedge clk) begin q <= d; r = r * 2; end
endmodule
module mid(input clk, input [3:0] d, output [7:0] q);
  genvar i;
  generate for (i = 0; i < 2; i = i + 1) begin : g
    leaf u(.clk(clk), .d(d + i), .q(q[i*4+:4]));
  end endgenerate
  wire w = q[0];
endmodule
module dumpvars1;
  reg clk = 0; reg [3:0] d = 0; wire [7:0] q; reg [7:0] mem[0:3]; tri0 t; reg [15:0] big = 16'hxz01;
  mid m(clk, d, q);
  always #5 clk = ~clk;
  reg [8*16:1] nm;
  integer fd, show; reg [8*80:1] line;
  initial begin
    nm = "dumpvars1.vcd"; $dumpfile(nm);
    $dumpvars(1, dumpvars1.m); $dumpvars(0, clk, d, t, big, nothing); $dumpvars(0, dumpvars1.m.g[1]); $dumpvars(0, m.w, m.g[0].u.n);
    #7 d = 5; big = 16'h00f0;
    #10 d = 6; #0 d = 7;
    #10 $dumpoff; d = 1;
    #10 $dumpon; d = 2;
    #10 $dumpall;
    #0.3 big = 16'hzzzz; $dumpflush;
    #10 $dumpvars(0, dumpvars1);  // Too late
    $dumplimit(100); clk = 0; #1 $dumpflush;
    #1 fd = $fopen("dumpvars1.vcd", "r"); show = 0;
    while ($fgets(line, fd) != 0) begin
      if (line == "$timescale\n") show = 1;
      if (show) $write("%0s", line);
    end
    $finish;
  end
endmodule
