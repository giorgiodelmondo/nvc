// Assignment to a concatenation of local variables and signals
module concat10;
  logic [7:0]  g;
  logic [7:0]  h = 0;
  logic [99:0] w;
  int          i = 2;

  initial begin : b
    logic [7:0]  p;
    logic [69:0] q;
    {p, g} = 16'h1234;
    if (p !== 8'h12 || g !== 8'h34) $fatal(1, "1: %h %h", p, g);
    {g, p} = 16'h5678;
    if (p !== 8'h78 || g !== 8'h56) $fatal(1, "2: %h %h", p, g);
    {g[3:0], p, h[7:4]} = 16'hdef0;
    if (p !== 8'hef || g !== 8'h5d || h !== 0) $fatal(1, "3: %h %h %h", p, g, h);
    {w, p[i +: 2], q, g[i]} = {100'habc_0000_0000_0000_0000_0123, 2'b01, 70'h3f_1234_5678_9abc_def0, 1'b0};
    if (w !== 100'habc_0000_0000_0000_0000_0123) $fatal(1, "4: %h", w);
    if (p !== 8'he7 || g !== 8'h59) $fatal(1, "5: %h %h", p, g);
    if (q !== 70'h3f_1234_5678_9abc_def0) $fatal(1, "6: %h", q);
    i = 20;                       // Out of range
    {p[i], h, g[i +: 4]} = 13'h0a55;
    if (p !== 8'he7 || g !== 8'h59 || h !== 8'ha5) $fatal(1, "7: %h %h %h", p, g, h);
    $display("PASSED");
  end
endmodule
