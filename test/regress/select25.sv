// Bit, part and element selects with an index wider than 32 bits
module select25;
  reg [69:0] i70; reg [47:0] i48; reg [63:0] i64; reg signed [79:0] s80; reg [127:0] v = 128'h8000_0000_0000_0000_0123_4567_89ab_cdef;
  reg [7:0] mem[0:7]; int da[] = '{10, 20, 30}; int q[$] = '{5, 6}; reg [3:-4] r = 8'hc5; int as[*]; reg [3:0] nb;
  int errors = 0;
  task chk(int n, logic ok); if (ok !== 1) begin errors++; $display("FAILED %0d", n); end endtask
  initial begin
    foreach (mem[k]) mem[k] = k + 1;
    i70 = 2; i48 = 1; i64 = 3; s80 = -2;
    chk(1, v[i70] === 1'b1); chk(2, v[i70 +: 4] === 4'hb); chk(3, mem[i70] === 3); chk(4, mem[i48] === 2); chk(5, mem[i64] === 4);
    chk(6, da[i70] == 30); chk(7, q[i48] == 6); chk(8, r[s80] === 1'b1 && r[s80 +: 3] === 3'b001); chk(9, mem[i70 + 3][i48] === 1'b1);
    i70 = 70'h10_0000_0000_0000_0002; i48 = 48'h8000_0000_0001; i64 = 64'h2000_0000_0000_0000; s80 = -(80'sd1 <<< 70);
    chk(11, v[i70] === 1'bx); chk(12, v[i70 +: 4] === 4'bx); chk(13, mem[i70] === 8'bx); chk(14, mem[i48] === 8'bx); chk(15, mem[i64] === 8'bx);
    chk(16, da[i70] == 0); chk(17, q[i48] == 0); chk(18, r[s80] === 1'bx); chk(19, da[i64] == 0); i64 = 64'h1_0000_0000; chk(20, mem[i64] === 8'bx); chk(21, da[i64] == 0);
    mem[i70] = 99; mem[i48] = 99; mem[i64] = 99; v[i70] = 1; v[i48 +: 2] = 3; da[i70] = 7; q[i48] = 7;
    foreach (mem[k]) chk(30 + k, mem[k] === k + 1); chk(40, v[3:0] === 4'hf && da[2] == 30 && q[1] == 6 && q.size() == 2);
    i70 = 127; v[i70] = 0; chk(41, v[127:120] === 0); i70 = 7; mem[i70] = 8'h55; chk(42, mem[7] === 8'h55); i70[69] = 1'bx; chk(43, mem[i70] === 8'bx); mem[i70] <= 1; #1 chk(44, mem[7] === 8'h55);
    repeat (70'd3) i48++; chk(45, i48 === 48'h8000_0000_0004); s80 = 80'd5; #(s80) chk(46, $time == 6); i70 = 4; chk(47, (8'd1 << i70) === 8'd16); 
    if (errors == 0) $display("PASSED");
  end
endmodule
