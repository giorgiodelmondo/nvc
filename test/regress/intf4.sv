// Interfaces that are declared after the modules which use them
module sub(late b, output logic [b.W-1:0] o);
  localparam X = b.W * 2;
  logic [X-1:0] y;

  assign o = b.d;

  if (b.W == 6) begin : g
    initial #1 $display("six");
  end

  initial begin
    b.q.a = 3;
    b.m[2] = 9;
    b.z[1].b = 7;
    #2 $display("%0d %0d %0d", $bits(o), $bits(y), X);
    $display("%h %h %h %0d", b.q.a, b.m[2], b.z[1].b, $bits(b.q));
  end
endmodule

interface late #(parameter W = 4);
  typedef struct packed { logic [3:0] a, b; } pair_t;
  logic [W-1:0] d;
  pair_t        q;
  pair_t        z [0:1];
  logic [3:0]   m [4];
endinterface

module intf4;
  late #(6) b();
  localparam Y = b.W + 1;
  logic [5:0]     o;
  logic [b.W-1:0] z;
  logic [Y:0]     q;

  sub s1(.*);

  if (b.W > 5) begin : h
    initial $display("h");
  end

  for (genvar i = 0; i < b.W; i += 3) begin : k
    initial #(i + 10) $display("k%0d", i);
  end

  assign z = b.d;

  initial begin
    b.d = 6'h2a;
    #3 $display("%h %h %0d %0d %0d", o, z, Y, $bits(z), $bits(q));
  end
endmodule
