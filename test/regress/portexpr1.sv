// Ports with an expression in the list of ports
module two(.p({a, b}), .q(r), {c, d}, e[1:0], e[3:2], , .s(s));
  parameter W = 4;
  input [W-1:0] a, c;
  input s;
  output [W-1:0] b;
  output reg d;
  output r;
  input [3:0] e;
  assign b = a + 1;
  assign r = ^e;
  always @(c) d = |c;
endmodule
module bi(.io(pad), .x({y, x}));
  inout [3:0] pad; input y, x;
  assign pad = y ? {4{x}} : 4'bz;
endmodule
module tri2(.io({h, l}));
  inout [1:0] h, l;
endmodule
module portexpr1;
  int errors = 0;
  `define check(a, b) if ((a) !== (b)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, a, b); end
  reg [3:0] a = 3, c = 0; reg [3:0] e = 4'b0100;
  wire [3:0] b; wire q, d;
  wire [3:0] wa = a, wc = c;
  two #(4) u(.p({wa, b}), .q(q), .s(1'b0));
  wire q2, d2; wire [3:0] b2;
  two u2({wa, b2}, q2, {wc, d2}, e[1:0], e[3:2], , 1'b1);
  wire [3:0] io; reg y = 0, x = 1, t = 0;
  bi u3(.io(io), .x({y, x}));
  assign io = t ? 4'b0110 : 4'bz;
  wire [3:0] hl; tri2 u5(.io(hl)); assign hl[2] = 0; assign hl[1] = 1;
  initial begin
    #1 `check(b, 4); `check(b2, 4); `check(q2, 1); `check(d2, 0);
    `check(u2.e, 4'b0100); `check(u.a, 3);
    a = 9; c = 2; e = 4'b0101;
    #1 `check(b, 10); `check(b2, 10); `check(q2, 0); `check(d2, 1);
    `check(io, 4'bz);
    `check(hl, 4'bz01z); `check(u5.h, 2'bz0); `check(u5.l, 2'b1z); 
    y = 1; #1 `check(io, 4'b1111);
    y = 0; t = 1; #1 `check(u3.pad, 4'b0110);
    if (errors == 0) $display("PASSED");
  end
endmodule
