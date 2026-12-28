// Signed parameters without a range, release of a variable with a
// continuous assignment, the type of ! and foreach without the last index

interface bus;
  logic [7:0] d;
  modport half (input .lo(d[3:0]), .both({d[0], d[7]}));
  logic s = 1'b0, t = 1'b1;
  modport swap (input .s(t), .t(s), .n(s + 2'd1));
endinterface

module user (bus.half b, output logic [3:0] o, output logic [1:0] p);
  assign o = b.lo;
  assign p = b.both;
endmodule

module swapped (bus.swap b, output logic [3:0] o);
  assign o = {b.s, b.t, b.n};
endmodule

module sp #(parameter signed A = 0, parameter B = 0,
            parameter signed W = 0) (output int a, b, output logic neg);
  assign a = A >>> 1;
  assign b = B >>> 1;
  assign neg = W < 0;
endmodule

module follow (input logic [3:0] i, output logic [3:0] o);
  assign o = i;
endmodule

module small31;
  int errors = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %h /= %h", `__LINE__, got, want); end

  int a, b;
  logic neg;
  sp #(.A(8'hf8), .B(8'hf8), .W({1'b1, 80'd0})) s (a, b, neg);

  logic [3:0] i = 4'h3, r = 4'h9;
  wire  [3:0] o;
  follow f (i, o);

  bus h ();
  wire [3:0] lo;
  wire [1:0] both;
  user u (h, lo, both);
  wire [3:0] sw;
  swapped w (h, sw);

  real zero = 0.0, two = 2.0;
  int m [2][3], n [2][2][2], sum;

  logic [1:0][1:0][3:0] p;
  localparam logic [1:0][2:0][3:0] T = '{'{4'd1, 4'd2, 4'd3}, '{default: 4'd7}};
  bit [2:0][1:0][7:0] q;

  initial begin
    h.d = 8'h5a;
    #1;
    `CHECK(a, -4)
    `CHECK(b, 124)
    `CHECK(neg, 1'b1)
    `CHECK(lo, 4'ha)
    `CHECK(both, 2'b00)
    `CHECK(sw, 4'b1001)

    force f.o = 4'hc;
    #1 `CHECK(o, 4'hc)
    i = 4'h5;
    #1 `CHECK(o, 4'hc)
    release f.o;
    #1 `CHECK(o, 4'h5)
    force r = 4'h1;    // No driver: keeps the forced value
    release r;
    #1 `CHECK(r, 4'h1)

    `CHECK({!zero, 1'b1, !two}, 3'b110)
    `CHECK(!zero, 1'b1)
    `CHECK(8'(!zero) + 8'd1, 8'd2)

    sum = 0;
    foreach (m[x, ]) sum += x + 1;
    `CHECK(sum, 3)
    sum = 0;
    foreach (n[, y, ]) sum += y + 1;
    `CHECK(sum, 3)

    p = '{'{4'd1, 4'd2}, '{4'd3, 4'd4}};
    `CHECK(p, 16'h1234)
    p[1] = '{4'd5, 4'd6};
    `CHECK(p, 16'h5634)
    p = '{default: '{4'd8, 4'd9}};
    `CHECK(p, 16'h8989)
    `CHECK(T, 24'h123777)
    q = '{2: '{8'h11, 8'h22}, default: '{default: 8'h33}};
    `CHECK(q, 48'h112233333333)
    if (errors == 0) $display("PASSED");
    $finish;
  end
endmodule
