module twostate1;
  // Comparisons of two-state operands must never give an unknown result
  function automatic logic [5:0] cmp(input int x, input int y);
    int a, b;
    a = x; b = y;
    return {a == b, a != b, a < b, a <= b, a > b, a >= b};
  endfunction

  function automatic logic [3:0] cmp8(input bit [7:0] x, input bit [7:0] y);
    bit [7:0] a, b;
    a = x; b = y;
    return {a === b, a !== b, a && b, a || b};
  endfunction

  function automatic logic [5:0] wide(input bit [99:0] x,
                                      input bit [99:0] y);
    bit [99:0] a, b;
    a = x; b = y;
    return {a == b, a != b, a < b, a <= b, a > b, a >= b};
  endfunction

  function automatic int meet(input int x, input int y);
    int a, b;
    a = x; b = y;
    begin : search
      while (a < 1000) begin
        if (a == b) disable search;
        a = a + 1;
        b = b - 1;
      end
    end
    return a;
  endfunction

  bit failed = 0;

  task check(input logic [5:0] got, input logic [5:0] want, input int id);
    if (got !== want) begin
      $display("FAILED %0d: %b !== %b", id, got, want);
      failed = 1;
    end
  endtask

  initial begin
    check(cmp(1, 0), 6'b010011, 1);
    check(cmp(1, 1), 6'b100101, 2);
    check(cmp(1, 2), 6'b011100, 3);
    check(cmp(-1, 2), 6'b011100, 4);
    check(cmp8(1, 1), 4'b1011, 5);
    check(cmp8(0, 1), 4'b0101, 6);
    check(cmp8(0, 0), 4'b1000, 7);
    check(wide(100'h1, 100'h1), 6'b100101, 8);
    check(wide(100'h1, 100'h80000000000000000000), 6'b011100, 9);
    check(meet(0, 10), 5, 10);
    check(meet(3, 9), 6, 11);
    if (!failed) $display("PASSED");
  end
endmodule
