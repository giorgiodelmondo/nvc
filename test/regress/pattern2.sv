// Assignment patterns with elements associated by position
module pattern2;
  typedef struct packed { logic [3:0] a; logic signed [7:0] b; byte c; } s_t;

  s_t s;
  logic [0:3] u;
  logic [3:0] d;
  logic [3:0] x = 4'hf, y = 4'h1;
  logic signed [3:0] n = -2;

  initial begin
    s = '{4'd1, 8'd2, 8'd3};
    if (s !== 20'h10203)
      $fatal(1, "s: %h != 10203", s);
    u = '{1'b1, 1'b0, 1'b1, 1'b1};
    if (u !== 4'b1011)
      $fatal(1, "u: %b != 1011", u);
    d = '{1'b1, 1'b0, 1'b1, 1'b1};
    if (d !== 4'b1011)
      $fatal(1, "d: %b != 1011", d);
    // Expressions have the width and sign of the member they are assigned to
    s = '{x, n, x + y};
    if (s !== 20'hffe10)
      $fatal(1, "s: %h != ffe10", s);
    s = '{a: x + y, default: x + y};
    if (s !== 20'h01010)
      $fatal(1, "s: %h != 01010", s);
    $display("PASSED");
  end
endmodule
