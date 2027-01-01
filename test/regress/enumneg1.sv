// Values of an enumeration are converted to the base type
module enumneg1;
  typedef enum logic [2:0] { NONE = 0, ONES = ~0 } small_t;
  typedef enum logic [3:0] { LAST = -1 } last_t;
  typedef enum logic signed [3:0] { MINUS = -2 } signed_t;
  typedef enum logic [3:0] { A = 1, B = 3, C = 4 } abc_t;
  logic [ONES:0] a;
  logic [LAST:0] l;
  logic [MINUS:0] m;
  localparam int N = ONES;
  abc_t v = A;
  int count = 0;
  genvar g;
  for (g = 0; g < ONES; g++) begin : loop
    initial count++;
  end
  initial begin
    #1;
    if ($bits(a) == 8 && $bits(l) == 16 && $bits(m) == 3 && N == 7
        && count == 7 && ONES == 7 && MINUS == -2
        && v.prev(4294967295) == A && v.next(32'hffffffff) == A
        && v.next(32'h80000000) == C && v.prev(32'h80000000) == B
        && v.next() == B && v.prev() == C)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d %0d %0d %0d %0d", $bits(a), $bits(l),
               $bits(m), N, count, v.next(32'h80000000),
               v.prev(32'h80000000));
  end
endmodule
