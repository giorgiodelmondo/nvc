// Generated statements, the results were compared with another simulator
module genexpr3;
  integer i, j, k, n;
  reg clk;
  reg [34:4] v0;
  reg signed [2:0] v1;
  reg signed [65:1] v2;
  reg [16:1] v3;
  reg [89:0] v4;
  reg signed [8:0] v5;
  reg signed [4:12] v6;
  reg [1:9] v7;
  reg [1:0] v8;
  reg signed [0:15] v9;
  reg [9:1] v10;
  reg [39:0] v11;
  reg [7:0] m0 [0:6];
  reg [7:0] m1 [2:17];
  reg [15:0] m2 [0:6];
  struct packed { logic [4:0] a; logic [0:0] b; logic [11:0] c; } s0;
  struct packed { logic [2:0] a; logic [39:0] b; logic [7:0] c; } s1;
  function [39:0] f0(input [15:0] a0);
    reg [43:0] l;
  begin l = 40'b0001000000z000110101001x1100110010010110; f0 = 40'b0000110111101001100001100101000001010010;
    l = $signed(m1[(v4 & 3'd7)]);
    l = $signed(m0[(v6 & 3'd7)]);
    f0 = (31'b0110100001000101101001z00000101 != v8);
    f0 = f0 ^ l;
  end endfunction
  function signed [0:0] f1(input signed [6:0] a0);
    reg [4:0] l;
  begin l = 1'sbx; f1 = 1'b1;
    if ((8'b1111xz11 >= a0)) begin
      l = ((m2[(v4 & 3'd7)] * s0.a) >> (m2[(v10 & 3'd7)] & 5'd31));
    end
    if ((17'sb1000000x001010011 >> (m2[(v8 & 3'd7)] & 5'd31))) begin
      case (v10 & 4'd15)
        4'b1010: begin
          l = ($unsigned(4'b0110) <<< (s1 & 5'd31));
        end
        4'b0000, 4'b0111: begin
          f1 = ({v6[5:11]} >>> (v10[10] & 5'd31));
        end
        default: begin
          l = (l << (v10 & 5'd31));
        end
      endcase
      l = (m0[(v0 & 3'd7)] >= (3'sb001 > v0));
    end else begin
      l &= 2'b01;
      l = (17'b01010010110111010 * m2[(v6 & 3'd7)]);
    end
    l = (v9[(v4 & 3'd7) +: 6] - v11[10 +: 10]);
    f1 = f1 ^ l;
  end endfunction
  function signed [32:0] f2(input signed [6:0] a0);
    reg [36:0] l;
  begin l = 33'b100100011010110001011010110111001; f2 = 33'b011101x11111011011010011010110110;
    f2 = ((! v9) ? $signed(s1.c) : (9'b101111100 << (v3[(v1 & 3'd7)] & 5'd31)));
    casez (v0 & 2'd3)
      2'b1?: begin
        f2 = 17'b10101010100100111;
      end
      2'b0?, 2'b0?: begin
        l *= 1'b1;
      end
      default: begin
        f2 = (v2 & {s1.a, v2});
      end
    endcase
    l = v1;
    f2 = f2 ^ l;
  end endfunction
  task t0(input [30:0] x, output [30:0] y);
  begin y = x;
    y = ((v3[6 -: 3] ^ 17'sb11z11101001000000) + $signed(v10));
    if (x[0]) y = y + 1;
  end endtask
  task t1(input [1:0] x, output [7:0] y);
  begin y = x;
    y = ((v11 - m2[(v3 & 3'd7)]) * (3'b101 * v3));
    if (x[0]) y = y + 1;
  end endtask
  task show(input integer c); begin
    $display("%0d rv0 %b", c, v0);
    $display("%0d rv1 %b", c, v1);
    $display("%0d rv2 %b", c, v2);
    $display("%0d rv3 %b", c, v3);
    $display("%0d rv4 %b", c, v4);
    $display("%0d rv5 %b", c, v5);
    $display("%0d rv6 %b", c, v6);
    $display("%0d rv7 %b", c, v7);
    $display("%0d rv8 %b", c, v8);
    $display("%0d rv9 %b", c, v9);
    $display("%0d rv10 %b", c, v10);
    $display("%0d rv11 %b", c, v11);
    for (n = 0; n < 7; n = n + 1) $display("%0d rm0.%0d %b", c, n, m0[n]);
    for (n = 2; n < 18; n = n + 1) $display("%0d rm1.%0d %b", c, n, m1[n]);
    for (n = 0; n < 7; n = n + 1) $display("%0d rm2.%0d %b", c, n, m2[n]);
    $display("%0d rs0 %b", c, s0);
    $display("%0d rs1 %b", c, s1);
  end endtask
  always @(posedge clk) begin : p1
    integer i, j, k;
    for (i = 0; i < 6; i = i + 1) begin
      {v3[i -: 10], v10[i +: 9]} <= ((v2[63:45] < 2'b10) ^ f0(v6[i]));
      if ((8'b100011x1 - 16'sb1011011000010100)) begin
        v3 <= ($signed(4'b0011) + f0(s1.b));
        {v11[i], v6[(v3 & 3'd7)]} <= $signed(v2);
      end else begin
        s1.a <= ((& m1[(v1 & 3'd7)]) + (31'b11000011111111001101011011110z0 ~^ v6[i]));
      end
    end
    casex (v10 & 4'd15)
      4'b?001: begin
        case (v0 & 3'd7)
          3'b100, 3'b111: begin
            {v1, v9} <= ((4'b1100 | v6[6]) * $unsigned(40'b1101010001000110111110110101101000001000));
          end
          3'b011: begin
            s0.b <= ((v1[(v10 & 3'd7)] >> (17'b00001110110z0011x & 5'd31)) - (v3[11] & s0.c));
          end
        endcase
      end
      4'b110?, 4'b10??: begin
        {v2, v9[(v0 & 3'd7) +: 9]} <= (| v8);
      end
      4'b1?00, 4'b?00?: begin
        v9[(v11 & 3'd7)] <= ((v3[(v5 & 3'd7)] >= m0[1]) - (s0.c ^ m2[(v2 & 3'd7)]));
      end
      default: begin
        v0[(v2 & 3'd7) +: 16] <= ((v4[(v6 & 3'd7)] ? m2[(v9 & 3'd7)] : 7'b0001100) <= (v6[6:10] >>> (3'b001 & 5'd31)));
      end
    endcase
    v4 <= {m2[6], v3[(v0 & 3'd7)]};
    v8 <= f1(s1.a);
  end
  initial begin
    clk = 0;
    v0 = 31'b0111z01110110111111010101100110;
    v1 = 3'b111;
    v2 = 65'sb1010111011000011010110100010x010001000011011001101111001000011010;
    v3 = 16'b1110011111000101;
    v4 = 90'b1101011011101110110011000100z011011010100110001001100001001111z101110111101010001010000101;
    v5 = 9'b111000110;
    v6 = 9'b101x11011;
    v7 = 9'b111001101;
    v8 = 2'b00;
    v9 = 16'b1010111000110111;
    v10 = 9'b111101010;
    v11 = 40'sb1011000100110100001000110101100010101101;
    for (n = 0; n < 7; n = n + 1) m0[n] = 8'b11011110 ^ n;
    for (n = 2; n < 18; n = n + 1) m1[n] = 8'b10110110 ^ n;
    for (n = 0; n < 7; n = n + 1) m2[n] = 16'sb1101111001111110 ^ n;
    s0 = 18'b000100111011110001;
    s1 = 51'b110001010100010011010110001010101010x10001010111100;
    for (i = 0; i < 3; i = i + 2) begin
      casex (v8 & 2'd3)
        2'b0?, 2'b??: begin
          casez (v11 & 2'd3)
            2'b?1: begin
              v3[4 -: 15] = {v11[(v11 & 3'd7)]};
            end
          endcase
        end
        2'b11: begin
          v8 = ((8'b01110111 - m2[1]) <= $unsigned(v3));
        end
        2'b11: begin
          casex (v11 & 4'd15)
            4'b0011, 4'b0?01: begin
              m2[i] = ((v0 >> (4'b0001 & 5'd31)) != (v1[2:0] >>> (33'b000011111001001000110001111011000 & 5'd31)));
            end
            4'b1?1?: begin
              v2 = f2(40'b1110011110100111110101011001001010101010);
            end
            4'b01??: begin
              v9 = {v1, v1};
            end
            default: begin
              v7[3:9] = $unsigned(v5);
            end
          endcase
        end
      endcase
    end
    for (i = 0; i < 9; i = i + 2) begin
      for (j = 5; j >= 0; j = j - 1) begin
        v9 = {v0, v6[10]};
      end
      for (j = 0; j < 6; j = j + 1) begin
        if ((~| v8)) begin
          v9 = $unsigned(33'b001z0110110111111100z001110111100);
          v11 = 4'b0001;
        end else begin
          v0[7] = ($unsigned(s0.a) - {v8, v3[15:8]});
          v0[j] = (f0(v6) > (1'b1 !== v0[7]));
        end
      end
    end
    for (i = 7; i >= 0; i = i - 1) begin
      v8--;
      v3 = ((v2 ~^ m2[i]) ~^ (v1[5] <= v5));
    end
    #1 show(0);
    if ((v3[9:7] ? v5 : 31'b0110110011011x10101010110z01001)) begin
      s1.a = $unsigned(v2[(v10 & 3'd7)]);
    end
    v8 &= 1'b1;
    for (i = 4; i >= 0; i = i - 1) begin
      m0[i] = i;
    end
    #1 show(1);
    clk = 1; #1 clk = 0; #1 show(2);
    if ((m1[(v11 & 3'd7)] ^ v11[23:8])) begin
      casex (v9 & 3'd7)
        3'b0?0, 3'b?0?: begin
          for (i = 0; i < 1; i = i + 2) begin
            v7 = ((1'sb1 + 63'b001011011100101001101011011011111111110100000010100101000101011) & $signed(i));
            {v10, v3} = ((m0[i] * m2[6]) ^ $unsigned(m2[2]));
          end
        end
        3'b0?0, 3'b00?: begin
          for (i = 0; i < 8; i = i + 2) begin
            v1[9 +: 1] = ((s0.b ~^ 16'sb001011101011000z) != (s0 ? i : v2));
          end
        end
        default: begin
          v8 = ($unsigned(v2[10 -: 11]) <<< (m2[1] & 5'd31));
        end
      endcase
      v10 = ((32'b00000010111000101000110101010001 * v3) | (v2 > v3[(v7 & 3'd7)]));
    end else begin
      v11[37:28] = ($signed(v10[6]) ~^ (s0.c + v10));
      case (v7 & 4'd15)
        4'b1110, 4'b0110: begin
          v11[(v1 & 3'd7)] = ((m0[0] - v7) == (m1[(v7 & 3'd7)] ~^ 32'sb11111001011011001100110010100010));
        end
        4'b1010: begin
          for (i = 3; i >= 0; i = i - 1) begin
            v9[4:5] = ((m2[i] != 63'b10010101001001100101010111001110zx10010100110101001101110101001) ~^ (| v0));
          end
        end
        default: begin
          s1.b = ((m0[(v0 & 3'd7)] + v4[8]) ? (4'b1011 ? v4[(v3 & 3'd7) -: 19] : v6) : (v8 | 3'b001));
        end
      endcase
    end
    v1[(v9 & 3'd7) -: 2] = ((v2 & 32'sb11001000100001001011000000010011) >> (4'b0110 & 5'd31));
    i = 0;
    while (i < 5) begin
      v5[8:0] = (f1(v6) ^ {v4, v9});
      i = i + 1;
    end
    #1 show(3);
    if ((s1.a & v8)) begin
      v0[0] = {s1.a, 3'b110, v11};
      m0[5] = ((v9[(v11 & 3'd7)] | v9) - (m1[5] ^ 16'sb1010010111110011));
    end else begin
      v1 = ((v10[(v11 & 3'd7)] !== v11[7 +: 9]) & (40'b1z01011000011000001100110001010110111010 ? 17'sb00000001110011100 : v9[(v2 & 3'd7)]));
      {v2, v3[8 -: 5]} = ((v7 * 3'sb0z0) <<< (63'b000100110111101001101111001010000010001110100111101111000000001 & 5'd31));
    end
    v9 = (7'sb1110000 | (m0[(v10 & 3'd7)] <<< (v9[9] & 5'd31)));
    for (i = 0; i < 8; i = i + 1) begin
      v0[2] = v7[11];
      v10 = {v6, v8};
    end
    #1 show(4);
    clk = 1; #1 clk = 0; #1 show(5);
    i = 0;
    while (i < 3) begin
      j = 0;
      while (j < 1) begin
        v5[2 +: 2] = (^ v1[1]);
        j = j + 1;
      end
      i = i + 1;
    end
    v1 |= 3'b111;
    #1 show(6);
    casez (v9 & 2'd3)
      2'b?0: begin
        for (i = 0; i < 9; i = i + 2) begin
          for (j = 0; j < 4; j = j + 2) begin
            v10 = f0(v7);
          end
          for (j = 0; j < 8; j = j + 1) begin
            s0.b = f1(v3);
            m2[1] = ((v5[6] ? m2[i] : 2'sb11) * (i <= m0[0]));
          end
        end
      end
      2'b1?: begin
        v7[4:4] = 8'sb1z110100;
      end
      2'b?1: begin
        v8 ^= 2'b11;
      end
      2'b?0: begin
        {v6[8 +: 6], v10} = ((v11 == m2[6]) ? (v6 ? v10 : v2) : (v4 != 7'b0100011));
      end
    endcase
    {v3[10], v9[2:14]} = $unsigned(m0[0]);
    #1 show(7);
    clk = 1; #1 clk = 0; #1 show(8);
    m0[(v5 & 3'd7)] = (f0(v4) ? (m2[(v2 & 3'd7)] - v0) : (33'b11000110101001011011011x000010111 + v3));
    if ((v11 ^ 7'sb000x000)) begin
      v9[1:9] = ((~| v0[(v1 & 3'd7)]) ? f2(17'sb1100101z111100110) : (v10 > 7'sbz101110));
      for (i = 2; i >= 0; i = i - 1) begin
        s0.b = ((v0[i -: 6] === 17'b01001000110010100) >>> (33'b110001101111111110010011010z01101 & 5'd31));
      end
    end
    #1 show(9);
    if ((v11[(v0 & 3'd7) -: 1] + 32'b01010011101z10111110000101100x10)) begin
      v4[53:53] = ((7'b11011z1 >= v1[6]) * (v10[8:7] + s1.c));
      casez (v5 & 2'd3)
        2'b?0, 2'b01: begin
          s1 = ((m0[2] | v1) <= (s1 ? m0[3] : v3));
        end
        default: begin
          v3 = v5[8:2];
        end
      endcase
    end else begin
      {v10[(v11 & 3'd7)], v8} = ((v8 & 9'b0001z0000) ~^ (v11[31:13] != v7[6:8]));
    end
    v5[7:3] = ({m0[11], m2[7], s0.c} ? (v11 <<< (m1[5] & 5'd31)) : (s0.c & v0));
    for (i = 0; i < 5; i = i + 1) begin
      for (j = 0; j < 2; j = j + 2) begin
        v1 = ((v3 & j) & (~ v0[i -: 7]));
        for (k = 0; k < 4; k = k + 2) begin
          s0 = (k ^ f2(v4));
          v1 = ((m1[i] === v7[k]) & (j ^ k));
        end
      end
    end
    #1 show(10);
    clk = 1; #1 clk = 0; #1 show(11);
    $finish;
  end
endmodule
