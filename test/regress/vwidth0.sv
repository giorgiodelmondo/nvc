// The width of a vector is given by an unsigned parameter which is zero:
// the bound W - 1 is minus one as with a signed parameter
module vwidth0_sub #(parameter int unsigned W = 0, parameter int S = 0) ();
  typedef logic [W-1:0] vec_t;
  typedef struct packed { vec_t x; vec_t y; } pair_t;

  vec_t a;
  logic [S-1:0] b;
  logic [W-1:0][3:0] c;
  pair_t p;

  // Different bits have different drivers
  assign p.x = 1;
  assign p.y = 2;
endmodule

module vwidth0;
  vwidth0_sub u0 ();
  vwidth0_sub #(3, 3) u3 ();

  initial begin
    #1;
    if ($bits(u0.a) == 2 && $bits(u0.b) == 2 && $bits(u0.c) == 8
        && $bits(u0.p) == 4 && $left(u0.a) == -1 && u0.p === 4'b0110
        && $bits(u3.a) == 3 && $bits(u3.p) == 6 && u3.p === 6'b001010)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d %0d %b %b", $bits(u0.a), $bits(u0.b),
               $bits(u0.c), $left(u0.a), u0.p, u3.p);
  end
endmodule
