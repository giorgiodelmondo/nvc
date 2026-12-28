module always10;
  reg clk = 0, a = 0, b = 0; integer n1=0,n2=0,n3=0,n4=0; reg [3:0] t, u; event e;
  reg [3:0] q=0, r=0; integer err=0;
  always @(posedge clk) begin n1 = n1 + 1; q <= q + 1; end
  // writes a variable in its own list: must not wake itself
  always @* begin t = a + b; t = t + 1; u = t; n2 = n2 + 1; end
  // clears its own clock while it runs
  reg s = 0;
  always @(posedge s) begin n3 = n3 + 1; s = 0; if (n3 < 5) s = 1; end
  // task without and with a delay
  task ok; begin r = r + 1; end endtask
  task slow; begin #1 r = r + 1; end endtask
  always @(posedge clk) ok;
  always @(negedge clk) begin slow; n4 = n4 + 1; end
  // nonblocking assignment to its own list wakes it again
  reg [2:0] c = 0;
  always @(c or a) if (c < 5) c <= c + 1;
  integer ne = 0;
  always @(e) begin ne = ne + 1; if (ne == 1) -> e; end
  initial begin
    #1 n2 = 0; a = 1; #1;
    if (n2 != 1 || t != 2 || u != 2) begin err=err+1; $display("comb %0d %0d %0d", n2, t, u); end
    if (c != 5) begin err=err+1; $display("c %0d", c); end
    s = 1; #1;
    if (n3 != 1 || s != 1) begin err=err+1; $display("s %0d %b", n3, s); end
    s = 0; #1 s = 1; #1;
    if (n3 != 2) begin err=err+1; $display("s2 %0d", n3); end
    -> e; #1 -> e; #1;
    if (ne != 2) begin err=err+1; $display("ne %0d", ne); end
    repeat (6) #5 clk = ~clk;
    #3;
    if (n1 != 3 || q != 3 || r != 6 || n4 != 3) begin err=err+1; $display("clk %0d %0d %0d %0d", n1, q, r, n4); end
    if (err == 0) $display("PASSED"); $finish;
  end
endmodule
