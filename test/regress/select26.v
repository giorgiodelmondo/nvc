// Part selects with the opposite direction to the declaration
module select26;
  parameter N = 4;
  reg [3:0] r;
  reg [0:3] q;
  wire [3:0] w;
  assign w[0:1] = 2'b10;
  initial begin
    r = 5;
    q = 4'b0011;
    if (N > 4) r = r[N-1:4];   // Never executed
    r[2:3] = 1;
    $display("%b %b", r, r[0:1]);
    q[3:2] = 2'b01;
    $display("%b %b %b", q, q[1:0], w);
    $display("%b %b", r[2:2], q[2:2]);
  end
endmodule
