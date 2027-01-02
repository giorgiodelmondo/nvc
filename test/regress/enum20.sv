// Base type with a range only, text of a literal and calls of functions in
// the compilation unit which are declared later
module enum20;
  typedef enum [2:0] { ONES = ~0, B = 2 } t3;
  typedef enum logic [1:0] { P, Q } e_t;

  t3             x = ONES;
  logic [ONES:0] w;
  e_t            v = Q;
  localparam e_t L = Q;
  string         s;

  initial begin
    if ($bits(x) != 3 || x !== 3'b111 || $bits(w) != 8)
      $display("FAILED 1 %0d %b %0d", $bits(x), x, $bits(w));
    s = $sformatf("%p %p %p %p %p", x, v, Q, L, e_t'(0));
    if (s != "ONES Q Q Q P")
      $display("FAILED 2 %s", s);
    if ($unit::later(4) != 5)
      $display("FAILED 3");
    $display("PASSED");
  end
endmodule

function automatic int later(int n);
  return n + 1;
endfunction
