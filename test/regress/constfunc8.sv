// Static variables of a constant function are initialised on each call
module constfunc8;
  int errors = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  function int sum(input int a);
    static int total = 10;
    total = total + a;
    return total;
  endfunction

  function automatic int twice(input int a);
    static int calls = 0;
    calls++;
    return sum(a) + sum(a) + calls;
  endfunction

  localparam A = sum(1), B = sum(2);
  logic [sum(5):0] vec;

  always @(vec) begin
    static int edges = 0;
    edges++;
  end

  int r;

  initial begin
    `CHECK(A, 11)
    `CHECK(B, 12)
    `CHECK($bits(vec), 16)

    // Keeps its value between the calls in the simulation
    r = sum(1);
    `CHECK(r, 11)
    r = sum(1);
    `CHECK(r, 12)
    r = twice(0);
    `CHECK(r, 25)
    r = twice(0);
    `CHECK(r, 26)
    if (errors == 0) $display("PASSED");
  end
endmodule
