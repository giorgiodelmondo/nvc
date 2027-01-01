// Ports with unpacked dimensions which are declared inside the module
module vport5_sub(a, b, c, d, e, f);
  parameter N = 2;
  input  [3:0] a [N-1:0];
  output reg [3:0] b [0:1];
  input  c[N], d;
  output [7:0] e[1:0];
  wire   [7:0] e[1:0];
  output f[2];
  reg    f[2];

  always @* begin
    b[0] = a[0];
    b[1] = a[1] + d;
    f[0] = !c[0];
    f[1] = c[1];
  end

  assign e[0] = {a[1], a[0]};
  assign e[1] = 8'h55;
endmodule

module vport5_real(a, b);
  input  real a [1:0];
  output var int b[2];

  always_comb begin
    b[0] = int'(a[0] * 2);
    b[1] = int'(a[1] * 4);
  end
endmodule

module vport5;
  logic [3:0] a [1:0];
  wire  [3:0] b [0:1];
  logic       c[2], d;
  wire  [7:0] e[1:0];
  wire        f[2];
  real        r[1:0];
  int         n[2];

  vport5_sub u1 (a, b, c, d, e, f);
  vport5_real u2 (r, n);

  initial begin
    a = '{3, 4};
    c = '{1, 0};
    d = 1;
    r = '{1.5, 2.5};
    #1;
    if (b[0] !== 4 || b[1] !== 4) $fatal(1, "got %0d %0d", b[0], b[1]);
    if (e[0] !== 8'h34 || e[1] !== 8'h55) $fatal(1, "got %h %h", e[0], e[1]);
    if (f[0] !== 0 || f[1] !== 0) $fatal(1, "got %b %b", f[0], f[1]);
    if (n[0] != 5 || n[1] != 6) $fatal(1, "got %0d %0d", n[0], n[1]);
    c = '{0, 1};
    #1;
    if (f[0] !== 1 || f[1] !== 1) $fatal(1, "got %b %b", f[0], f[1]);
    $display("PASSED");
  end
endmodule
