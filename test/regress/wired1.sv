// Wired nets: 1800-2017 section 6.6.3 and port connections, section 23.3.3.7
module inw (inout wand p, input logic x, y);
  assign p = x;
  assign p = y;
endmodule

module outw (output wor p, input logic x, y);
  assign p = x;
  assign p = y;
endmodule

module drvw (input logic v, inout wire o);
  assign o = v;
endmodule

module wired1;
  logic              a, b, c;
  wand               w1;
  wor                w2;
  triand             w3;
  trior              w4;
  wand [3:0]         v1;
  wor logic [3:0]    v2;
  wor signed [3:0]   v3;
  wor                f [2];
  wand               i1 = a;
  wand               s1, w5, w6;
  wor                s2;
  wire               n1, n2;

  assign w1 = a, w2 = a, w3 = a, w4 = a;
  assign w1 = b, w2 = b, w3 = b, w4 = b;
  assign v1 = {a, b, c, 1'b1};
  assign v1[2:0] = {b, b, a};
  assign v2 = {a, b, c, 1'bz};
  assign v2[1] = b;
  assign v3 = 4'(a), v3 = 4'(b);
  assign f[0] = a;
  assign f[0] = b;
  assign f[1] = c;
  assign f[1] = a;
  assign i1 = b;

  // Strength is considered before the wired function
  assign (strong0, weak1) s1 = a;
  assign (strong0, strong1) s1 = b;
  assign (weak0, weak1) s2 = a;
  assign s2 = b;

  inw  u1(n1, a, b);     // The wire becomes a wand
  outw u2(n2, a, b);     // The wire becomes a wor
  inw  u3(w5, b, c);
  drvw u4(a, w6), u5(b, w6), u6(c, w6);

  function logic value(int i);
    case (i)
      0: return 1'b0;
      1: return 1'b1;
      2: return 1'bx;
      default: return 1'bz;
    endcase
  endfunction

  initial begin
    #1;
    c = 1;
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++) begin
        a = value(i);
        b = value(j);
        #1;
        $display("%b %b: %b %b %b %b | %b %b %b | %b %b %b %b | %b %b %b %b %b",
                 a, b, w1, w2, w3, w4, v1, v2, v3, n1, n2, w5, w6,
                 f[0], f[1], i1, s1, s2);
      end
    a = 0;
    b = 1;
    force w1 = 1;
    #1 $display("%b", w1);
    release w1;
    #1 $display("%b", w1);
    $finish;
  end
endmodule
