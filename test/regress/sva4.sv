// Results of concurrent assertions with random expressions and values
//
// The strings are the number of attempts that pass and fail at each tick of
// the clock, calculated for finite traces from the rules in 1800-2023
// sections 16.9 and 16.12.  Attempts which are vacuous are not counted.

module sva4;
  localparam N = 60, T = 40;
  logic clk = 0, rst = 0;
  int t = -1, errors = 0;
  int pass [N][T], fail [N][T];
  logic a = 0;
  logic [0:T-1] va = 40'b0101010001011001001100100100000001110101;
  logic b = 0;
  logic [0:T-1] vb = 40'b1011000001100101100011111110111110011100;
  logic c = 0;
  logic [0:T-1] vc = 40'b0010101001101101001010001100100110001111;
  logic d = 0;
  logic [0:T-1] vd = 40'b1111111001111111000000111010011011111001;
  logic [0:T-1] neg = 40'b0000000000010000010000010000110000000001;
  logic [0:T-1] nba = 40'b0000000100000000000000000000000010000000;

  default clocking @(posedge clk); endclocking

  sequence n2_10(x, y = 1); $past(b,2,a) or c; endsequence
  property n4_12; ($past(a,2)[*2]) and ($past(c,2,b)[*1:2]); endproperty
  sequence n8_20(x, y = 1); x[*2]; endsequence
  property n9_24(x, y = 1); (##[2:4] a) ##0 (x and x); endproperty
  property n10_25(x, y = 1); d; endproperty
  property n10_26; (b && c); endproperty
  sequence n11_27; $changed(b) ##[1:2] b; endsequence
  property n11_28(x, y = 1); ((n11_27) ##1 !c) |-> ((b || c)); endproperty
  sequence n12_29; $past(c,2,d) ##1 $changed(c); endsequence
  sequence n14_35; (b ##2 $past(a,3)) ##[2:3] (a ##[0:2] (b && b)); endsequence
  sequence n14_36; (b && d)[*2:4]; endsequence
  property n14_37; b; endproperty
  property n17_38(x, y = 1); b; endproperty
  property n18_39; ##[2:3] ((b || b) or c); endproperty
  property n18_40(x, y = 1); (d[*1:3]) or (n18_39); endproperty
  sequence n19_41(x, y = 1); ##[0:1] $past(b,2,d); endsequence
  property n19_42(x, y = 1); (##0 !x) ##[1:3] (##2 $past(x,1,x)); endproperty
  property n19_43; ($fell(b)[*1]) |=> (n19_42(d)); endproperty
  sequence n22_49; a ##1 b; endsequence
  property n22_50; ($stable(a) ##2 b) ##[0:2] (b ##2 !d); endproperty
  property n28_56; !d |=> (d); endproperty
  property n32_61(x, y = 1); ((d and !x) and !x) |-> (c[*2:3]); endproperty
  sequence n34_74; $past(b) and $past(a); endsequence
  property n35_75(x, y = 1); ##[1:2] (d and !x); endproperty
  sequence n36_76(x, y = 1); d[*2:4]; endsequence
  sequence n37_78(x, y = 1); x ##1 x; endsequence
  sequence n39_82(x, y = 1); b[*1]; endsequence
  property n40_83; (d || c) |=> (($fell(b) and $fell(a)) ##2 c); endproperty
  property n41_84; $past(b,2,a); endproperty
  sequence n42_85(x, y = 1); (x && d) ##[1:2] x; endsequence
  property n45_93; (($past(d,2,d) ##0 $fell(a)) ##[1:2] (c ##[2:3] $rose(b))) or ($changed(c)); endproperty
  sequence n46_100(x, y = 1); ##[1:3] $changed(c); endsequence
  property n47_101(x, y = 1); c; endproperty
  property n48_102(x, y = 1); !x or (!b ##0 b); endproperty
  sequence n50_104(x, y = 1); c ##2 c; endsequence
  property n50_105; ($rose(a)) and ((b || d) and (n50_104(d))); endproperty
  sequence n52_107; b ##0 $stable(a); endsequence
  property n54_109; a and (d or d); endproperty
  property n55_117(x, y = 1); x ##[2:$] (##[1:$] !a); endproperty

  p0: assert property (((d[*1]) |-> ((##[1:2] d) or (d[*2]))))
    pass[0][t]++; else fail[0][t]++;
  p1: assert property ((not (((##[2:4] d) ##[1:$] ((c || a) or b)) |-> (d))))
    pass[1][t]++; else fail[1][t]++;
  p2: assert property (disable iff (rst) ((a[*1:2]) |=> ((##0 !c) ##0 (n2_10(d)))))
    pass[2][t]++; else fail[2][t]++;
  p3: assert property (disable iff (rst) ((d || a) |=> (((d || c) ##1 (b ##[0:2] b)) |=> (d))))
    pass[3][t]++; else fail[3][t]++;
  p4: assume property (($stable(d) |=> ((b or b) and (n4_12))))
    pass[4][t]++; else fail[4][t]++;
  p5: assert property (($fell(a) ##[0:2] (a and d)))
    pass[5][t]++; else fail[5][t]++;
  p6: assume property (($changed(c) ##0 (a and !c)))
    pass[6][t]++; else fail[6][t]++;
  p7: assert property (disable iff (rst) (($fell(c)) or (c |=> (c))))
    pass[7][t]++; else fail[7][t]++;
  p8: assert property ((not ((n8_20(b)) or b)))
    pass[8][t]++; else fail[8][t]++;
  p9: assert property ((not ((a[*2:4]) |-> (n9_24(d)))))
    pass[9][t]++; else fail[9][t]++;
  p10: assert property ((not ((n10_25(a)) or (n10_26))))
    pass[10][t]++; else fail[10][t]++;
  p11: assert property (((($changed(d)[*1]) ##[1:2] a) |-> (n11_28(d))))
    pass[11][t]++; else fail[11][t]++;
  p12: assert property (disable iff (rst) (((c && c) and !b) ##2 (n12_29)))
    pass[12][t]++; else fail[12][t]++;
  p13: assume property ((($fell(c)[*0]) ##1 (a || a)))
    pass[13][t]++; else fail[13][t]++;
  p14: assume property (disable iff (rst) (((n14_35) |-> ($rose(d)[*2])) and ((n14_36) |=> (n14_37))))
    pass[14][t]++; else fail[14][t]++;
  p15: assert property ((((b[*0]) and !a) |=> (a ##0 ((c && d) ##[1:$] !b))))
    pass[15][t]++; else fail[15][t]++;
  p16: assert property (disable iff (rst) ($changed(b)))
    pass[16][t]++; else fail[16][t]++;
  p17: assert property (((b |=> (d)) and (d |=> (n17_38(d)))))
    pass[17][t]++; else fail[17][t]++;
  p18: assume property ((c |=> (n18_40(a))))
    pass[18][t]++; else fail[18][t]++;
  p19: assert property (((!d |-> (d ##[2:4] (n19_41(c)))) or (n19_43)))
    pass[19][t]++; else fail[19][t]++;
  p20: assert property (disable iff (rst) (($stable(a) and d)[*2:3]))
    pass[20][t]++; else fail[20][t]++;
  p21: assume property ((((b && d) or $changed(d)) ##2 a))
    pass[21][t]++; else fail[21][t]++;
  p22: assert property (((##0 (n22_49)) |=> (not (n22_50))))
    pass[22][t]++; else fail[22][t]++;
  p23: assert property ((d |-> ((!a or a) |-> ((d and d) ##1 (c[*2:4])))))
    pass[23][t]++; else fail[23][t]++;
  p24: assume property ((((b || c)[*0:2]) and ($stable(d) and c)))
    pass[24][t]++; else fail[24][t]++;
  p25: assume property (((c ##1 $rose(d)) ##[0:$] (c || a)))
    pass[25][t]++; else fail[25][t]++;
  p26: assert property (disable iff (rst) (not ((c && a) |=> (##2 $past(b,2,a)))))
    pass[26][t]++; else fail[26][t]++;
  p27: assert property (((!b |-> (b ##[0:1] (c ##1 b))) and (##[1:$] $stable(b))))
    pass[27][t]++; else fail[27][t]++;
  p28: assert property (disable iff (rst) (((d[*2]) or $past(b,3)) |-> (n28_56)))
    pass[28][t]++; else fail[28][t]++;
  p29: assert property (disable iff (rst) ((a or b) and (a ##[2:3] (d || b))))
    pass[29][t]++; else fail[29][t]++;
  p30: assert property ((##0 ($changed(d) ##2 $rose(a))))
    pass[30][t]++; else fail[30][t]++;
  p31: assert property (((not (d)) or (1'b1 |-> (d ##[2:3] (b[*2])))))
    pass[31][t]++; else fail[31][t]++;
  p32: assert property (disable iff (rst) (n32_61(b)))
    pass[32][t]++; else fail[32][t]++;
  p33: assert property (disable iff (rst) (not (c |=> ((a ##[1:$] c)[*1]))))
    pass[33][t]++; else fail[33][t]++;
  p34: assume property (((c ##[0:2] (b and c)) |-> (not ((n34_74) ##[0:$] b))))
    pass[34][t]++; else fail[34][t]++;
  p35: assume property (disable iff (rst) ((##1 (d ##0 c)) |-> (n35_75(a))))
    pass[35][t]++; else fail[35][t]++;
  p36: assert property (disable iff (rst) ((n36_76(b)) and $fell(b)))
    pass[36][t]++; else fail[36][t]++;
  p37: assert property (disable iff (rst) ((##0 c) |-> (not ((n37_78(b)) ##[0:1] d))))
    pass[37][t]++; else fail[37][t]++;
  p38: assume property (((a ##[2:$] b) ##0 (d or b)))
    pass[38][t]++; else fail[38][t]++;
  p39: assume property (((n39_82(a)) or b))
    pass[39][t]++; else fail[39][t]++;
  p40: assert property (disable iff (rst) (n40_83))
    pass[40][t]++; else fail[40][t]++;
  p41: assert property ((not (!c |-> (n41_84))))
    pass[41][t]++; else fail[41][t]++;
  p42: assert property (disable iff (rst) ($fell(c) |=> ((d or d) ##[0:2] (n42_85(c)))))
    pass[42][t]++; else fail[42][t]++;
  p43: assert property (($stable(d) |-> ((d && d))))
    pass[43][t]++; else fail[43][t]++;
  p44: assert property (($past(a) |=> ((##2 b)[*1])))
    pass[44][t]++; else fail[44][t]++;
  p45: assert property ((b |-> (n45_93)))
    pass[45][t]++; else fail[45][t]++;
  p46: assume property (((d || d) |=> (not ((n46_100(b)) ##[2:$] 1'b1))))
    pass[46][t]++; else fail[46][t]++;
  p47: assume property (disable iff (rst) ($fell(d) |-> ((b[*2]) or (n47_101(b)))))
    pass[47][t]++; else fail[47][t]++;
  p48: assert property (disable iff (rst) (n48_102(d)))
    pass[48][t]++; else fail[48][t]++;
  p49: assume property (disable iff (rst) (((d ##2 ($fell(a) ##[1:$] !c)) |-> (c)) or ($fell(c))))
    pass[49][t]++; else fail[49][t]++;
  p50: assume property (((b) or (n50_105)))
    pass[50][t]++; else fail[50][t]++;
  p51: assert property (disable iff (rst) ($past(d,1,b)))
    pass[51][t]++; else fail[51][t]++;
  p52: assert property ((not ((d && a) |-> ((c[*2:$]) ##[2:4] (n52_107)))))
    pass[52][t]++; else fail[52][t]++;
  p53: assert property ((((c || a) ##0 a) ##2 d))
    pass[53][t]++; else fail[53][t]++;
  p54: assert property (disable iff (rst) ((($past(b,1,a)[*0:2]) ##1 !a) |=> (not (n54_109))))
    pass[54][t]++; else fail[54][t]++;
  p55: assert property (disable iff (rst) (((n55_117(c)) or (b)) and (c ##[0:2] ($stable(b) and b))))
    pass[55][t]++; else fail[55][t]++;
  p56: assert property ((c))
    pass[56][t]++; else fail[56][t]++;
  p57: assert property (((d || c)[*1]))
    pass[57][t]++; else fail[57][t]++;
  p58: assert property (((a && b) |=> ((!d ##[1:2] a) ##[1:2] 1'b1)))
    pass[58][t]++; else fail[58][t]++;
  p59: assume property ((($rose(c) ##2 !a) ##[0:1] 1'b1))
    pass[59][t]++; else fail[59][t]++;

  function automatic int digit(input byte c);
    return c == "." ? 0 : c >= "a" ? c - "a" + 10 : c - "0";
  endfunction

  task check(input int n, input string p, f);
    for (int i = 0; i < T; i++)
      if (pass[n][i] != digit(p[i]) || fail[n][i] != digit(f[i])) begin
        errors++;
        $display("p%0d tick %0d: pass %0d fail %0d, expected %0d %0d", n, i,
                 pass[n][i], fail[n][i], digit(p[i]), digit(f[i]));
      end
  endtask

  always @(posedge clk) begin
    t = t + 1;
    if (nba[t]) begin
      rst <= 1;
      rst <= #2 0;
    end
  end

  initial begin
    for (int i = 0; i < T; i++) begin
      a = va[i]; b = vb[i]; c = vc[i]; d = vd[i];
      // Disable for a time step between two ticks or until the next one
      rst = neg[i];
      #1 if (i % 2) rst = 0;
      #4 clk = 1;
      #5 clk = 0;
    end
    check(0, ".111111...111111.......11.1...1.11111...",
          "........1........1..........1.........1.");
    check(1, "................e........5..2..4.....6..",
          "..................1111..................");
    check(2, "..........................1.............",
          "..1.1.1...1.11..1...2..............21.1.");
    check(3, "....11..................................",
          "................2..........2.........21.");
    check(4, "..............1......1..............11..",
          "..111111.1.11.111.11.11.11...1.1..1..1.1");
    check(5, "...1.1.....1...1......1................1",
          "11.1.1.121.11.11.121.11.12.121111111.111");
    check(6, "...1.1.....1.......1.............1......",
          "111.1.11111.1111111.1111111111111.111111");
    check(7, "11.1.1..1.11.11.11.1.111.111.11..111.11.",
          "...1.1........1.1..1.1....1.............");
    check(8, ".1..11111..11.1..111.......1.....11...11",
          "1.11.....11..1.11...1111111.11111..111..");
    check(9, "......................................1.",
          "1.2.2.211.2..21121..21121.2111111...2.21");
    check(10, ".......11.......1111.1.....1..........1.",
          "1111111..1111111....1.11111.1111111111.1");
    check(11, "....1...................................",
          "...........1..1.........................");
    check(12, "...............1........................",
          "1111.1..1111.11111.121111111.111.11111..");
    check(13, ".1.1.1...1.11..1..11..1..1.......111.1.1",
          "1.1.1.111.1..11.11..11.11.1111111...1.1.");
    check(14, "...............................1........",
          "....1...................................");
    check(15, "...........1.....1......................",
          ".1.1.1.11..1..1..11..11.11.1111111...1..");
    check(16, "111.1....1.1.111.1..1......1.....1.1..1.",
          "...1.11.1.1.1...1.11.111111..111..1.11.1");
    check(17, "..11......1..1.1......111.1..11.1..11...",
          ".1..1111...11.1.11...1...1.1...1.11..11.");
    check(18, "...1.1...111.11...1..1.1..1.11..11.....2",
          "........................................");
    check(19, ".......11.......1.1112...1..1..2.....1..",
          ".......................................1");
    check(20, "..............................1....1....",
          ".211111.1111.2.211111111.211...2.1..2111");
    check(21, ".....1...1.11..1..1......1.......11..1.1",
          ".11.211.1..11.1..21111..1.1121.1111...2.");
    check(22, "...1.......1.......1................11..",
          "..................1......1..1..1........");
    check(23, ".............1...........1......1....11.",
          ".1.2.2.2...2..2.2......1..11..1..111....");
    check(24, "..1.1.1...1.11.1..1.1...1...1.......1.1.",
          "11.1.1.111.1..1.11.1.111.111.1111111.1.1");
    check(25, "............................1..11......1",
          "11.2.2.21.12.12.21.2.211.111.11..211.11.");
    check(26, "...............1.....1..................",
          "1111111.1.11.11.11.111111.11.111.1111.1.");
    check(27, "...2.1....1.1...2.1..111111..2111.1.11.1",
          ".1..11111..11.1..111.......1.....11...11");
    check(28, "..........................1.............",
          "...................11...................");
    check(29, "...1.1.......11.....11.............111..",
          "1.1.1.1.1.1..11.11..11.11.11.111....1.1.");
    check(30, ".........1.1......1..............1.....1",
          ".121111.1.111111.11111.12..12111.1211.1.");
    check(31, "...1...11.1.....311111...21111.11...221.",
          "....11111...1.2..11........1.....1....11");
    check(32, ".............1..........................",
          ".1...2.....1..1..................11.....");
    check(33, "..........1..11.1....1....1...........1.",
          "11.1111.1..1..1.11.11111..11.11..111..1.");
    check(34, "....1.........11.1..1.1...11..1..11....1",
          "..........2.........................1...");
    check(35, "....1.1...1..11...........1.............",
          "......................................1.");
    check(36, "..1..1......1..1..................1.....",
          "1.11.11.111.11.1111111111111.111..111111");
    check(37, "....1.1.....1.1...1...................31",
          "...1......1...........1...2.............");
    check(38, "...1.....2...2.1....21..1...1......111..",
          "1.1.1.111.1..11.11..11.11.1111111...1.1.");
    check(39, "1.11.....11..1.11...1111111.11111..111..",
          ".1..11111..11.1..111.......1.....11...11");
    check(40, "......1.................................",
          ".111.11...1.11111..1.1..1111..11..1111..");
    check(41, "11.1.1.....1..1.11...111...........1....",
          "..1.1.11111.11.1..111...11111111111.1111");
    check(42, "......1......1.......................1..",
          "....................1......1............");
    check(43, ".111111...111111.......11.....1..1111...",
          "........1........11111......1.........1.");
    check(44, ".........1...1.11.....11..1..1.......1..",
          ".....1.1...........1..................11");
    check(45, "..11.....1.....21...11..1.1.21.1....1...",
          "1.................1...1..1....1.1..1.1..");
    check(46, ".......................................1",
          "....111111.1.11.211.1.....1.2.1..1.1..3.");
    check(47, ".........................1.....1.....1..",
          "...........................1............");
    check(48, "........1.......111111...1.1...1.....11.",
          "1111111..1111111......111.1..11..1111..1");
    check(49, "...2.1..1..1..21111111...211.1.1.1...21.",
          "...1.1.....................1............");
    check(50, "1.11.....11..1.11...1111111.11111..111..",
          ".1..11111..11.1..111.......1.....11...1.");
    check(51, ".111111.111111111......111.1..11.11111..",
          "1................111111...1..1........11");
    check(52, ".1.1.1.....1..1.11....1..........111....",
          "1.1.1.111.1..11.111111.1111111111...111.");
    check(53, "...1.1.....1.11.........1..........11..1",
          "1.1.1.121.1..11.12..22.11.1211111...111.");
    check(54, "..............1....1.1...1.1............",
          ".1.1.1...1.....1......1.................");
    check(55, "...1......2.....1....1..11.....1....11..",
          "11.1.11.1..1..2111.11111..11.11..111....");
    check(56, "..1.1.1..11.11.1..1.1...11..1..11...1111",
          "11.1.1.11..1..1.11.1.111..11.11..111....");
    check(57, "1111111..1111111..1.1.11111.111111111111",
          ".......11.......11.1.1.....1............");
    check(58, "...................1....................",
          "....1.....1............1..1.........1...");
    check(59, "....1.1.1.....1..1..1.....1...1.......1.",
          "11.1.1.11.12.11.11.1.121.111.11.1211.111");
    if (errors == 0)
      $display("PASSED");
  end
endmodule
