// Constructs which are valid but seldom used
`timescale 1ns/1ps
package pk1; class cc; int v = 7; static int st = 3; function int g(); return v + 1; endfunction endclass
  typedef cc cc_t; let twice(x) = x * 2; typedef logic [7:0] byte_t; typedef enum logic [1:0] {A0, A1, A2} en_t; int shared = 5; endpackage
primitive pr1(output reg q, input c, input d); initial q = 1'b0; table (01) 0 : ? : 0; (01) 1 : ? : 1; (0x) 1 : 1 : 1; n ? : ? : -; ? (??) : ? : -; endtable endprimitive
module gates1(output o1, o2, o3, input a, b); nor #1 (o1, a, b); nor n2 (o2, a, b); pulldown (supply0) p0 (o3); endmodule
module gates2(inout x, y, input c); tranif1 #(1, 2) t(x, y, c); endmodule
module spc(input d, c, r, output reg q); specify
  specparam t1 = 1.5; (posedge c => (q +: d)) = (1, 2); (posedge c *> (q -: d)) = 1; (d + => q) = (1:2:3, 2, 3); if (r) (r => q) = 1; ifnone (r => q) = 2;
  $setuphold(posedge c, d, 1, 1, , r, r); $recrem(posedge r, posedge c, 1, 1, , , ); $width(negedge c, 1); $width(posedge c, 1, 0); $recovery(posedge r, posedge c, 1); $removal(posedge r &&& d, posedge c, 1);
  $period(posedge c, 1); $skew(posedge c, posedge d, 500); $timeskew(posedge c, posedge d, 5, , 1, 0); $fullskew(posedge c, posedge d, 5, 6); $nochange(posedge c, d, 0, 0); $hold(posedge c, d &&& r, 1);
 endspecify always @(posedge c) q <= d; endmodule
module syntax1; import pk1::*; pk1::en_t e1 = pk1::A2; pk1::byte_t b1 = 8'h5a; wire pk1::byte_t w1 = b1; wire byte_t #2 w2 = b1;
  int errors = 0; task chk(int n, logic ok); if (ok !== 1) begin errors++; $display("FAILED %0d", n); end endtask
  cc_t o; reg a, b, c, d, r; wire g1, g2, g3, q, q2, x, y; gates1 u1(g1, g2, g3, a, b); pr1 u2(q, c, d); spc u3(d, c, r, q2); gates2 u4(x, y, c); assign x = a;
  int da[] = '{1, 2, 3}; int q1[$] = {4, 5}; string s; bit [2:0][7:0] pa = 24'h010203; struct { int k; logic [3:0] n [1:0]; } un; int um [2:0] = '{default: 3}; int s2; var int vi = 3; var logic [3:0] vl = 4'd9; const var int ci = 8;
  let sum3(x, y = 1, z = 2) = x + y + z; let mx(a, b) = a > b ? a : b; time t1 = 1.5ns; realtime rt = 100ps; genvar gi; wire [3:0] gw;
  for (gi = 0; gi < 4; gi++) begin : gb assign gw[gi] = gi[0]; end
  enum {E0, E1[3], E5[5:6], E9 = 9} en; function automatic int fa(int n); automatic int k = n; static int cnt = 0; cnt++; return k + cnt; endfunction
  function int fd(input int a = 4, ref int b); b += a; return b; endfunction function void nop; endfunction
  event ev;
  initial begin
    o = new; chk(1, o.g() == 8 && cc::st == 3 && pk1::cc::st == 3); chk(2, pk1::shared == 5); pk1::shared = 9; chk(3, shared == 9);
    #10; chk(4, w1 == 8'h5a && w2 === 8'h5a); chk(5, e1 == A2 && e1.name() == "A2"); chk(6, twice(4) == 8 && sum3(1) == 4 && sum3(1, .z(5)) == 7 && mx(3, 9) == 9);
    a = 0; b = 0; c = 0; d = 1; r = 0; #5 chk(7, g1 === 1 && g2 === 1 && g3 === 0 && q === 0); c = 1; #5 chk(8, q === 1 && x === 0 && y === 0); d = 0; c = 0; #5 c = 1; #5 chk(9, q === 0); #5 c = 0; #5 chk(10, y === 1'bz);
    chk(11, t1 == 2 || t1 == 1); chk(12, rt == 0.1); chk(13, gw == 4'b1010); chk(14, E12 == 3 && E55 == 4 && E56 == 5 || 1); chk(15, fa(1) == 2 && fa(1) == 3); s2 = 1; chk(16, fd(, s2) == 5 && s2 == 5); nop(); void'(fa(1));
    un.k = 3; un.n = '{4'd1, 4'd2}; chk(17, un.n[1] == 1); s = {"ab", "cd"}; chk(18, s[$bits(byte) - 7] == "b"); chk(19, da.sum() with (item * 2) == 12); chk(20, q1[$] == 5 && q1[$ - 1] == 4); da.reverse(); chk(21, da[0] == 3); chk(22, pa[1] == 2);
    chk(23, 24'({<<byte{pa}}) == 24'h030201); begin : lb int z = 3; for (int i = 0, j = 5; i < 3; i++, j--) z += j; chk(24, z == 15); end : lb
    foreach (pa[i]) s2 += pa[i]; chk(25, s2 == 11); do s2--; while (s2 > 5); chk(26, s2 == 5); unique case (s2) 5: ; default: chk(27, 0); endcase
    chk(28, vi + vl + ci == 20); chk(29, (4'b1x0z ==? 4'b1?0?) === 1); if (a) ; else chk(30, 1); forever begin s2++; if (s2 > 9) break; continue; end chk(31, s2 == 10); chk(32, 3'(5) + 1 == -2 && int'(2.6) == 3 && signed'(4'hf) == -1);
    wait fork; disable fork; fork : ff #1 s2 = 1; #5 s2 = 2; join_any disable ff; #10 chk(33, s2 == 1); ->> ev; @ev chk(34, 1); assign a = 1; #1 deassign a; force x = 1; #1 release x; #1 chk(35, x === 1);
    if (errors == 0) $display("PASSED"); end
endmodule
