// Variables declared in a block of a procedure in a module are static
// unless declared automatic: IEEE 1800-2023 section 6.21
module blockvar1;
  reg     clk = 0;
  integer n = 0, errors = 0;

  task check(input integer num, input integer got, input integer expect);
    if (got !== expect) begin
      errors = errors + 1;
      $display("FAIL %0d: got %0d expected %0d", num, got, expect);
    end
  endtask

  always @(posedge clk) n = n + 1;

  always @(posedge clk) begin : b1
    int k;
    #1 k = k + 1;
    check(1, k, n);
  end

  always @(posedge clk) begin : b2
    automatic int k;
    #1 k = k + 1;
    check(2, k, 1);
  end

  always @(posedge clk) begin : b3
    automatic int k = 7;
    #1 k = k + 1;
    check(3, k, 8);
  end

  always @(posedge clk) begin : b4
    integer   k;
    reg [7:0] m [0:1];
    if (k === 32'bx) begin
      k = 10;
      m[1] = 0;
    end
    m[1] = m[1] + 2;
    k = k + 1;
    #1 check(4, k, n + 10);
    check(5, m[1], 2 * n);
  end

  always begin : b5
    int k;
    #2;
    begin : inner
      int j;
      automatic int a;
      j = j + 2;
      a = a + 1;
      check(6, a, 1);
      k = k + 1;
      check(7, j, 2 * k);
      check(8, k, $time / 2);
    end
  end

  initial begin
    repeat (5) begin : r
      int k;
      #5 clk = 1;
      #5 clk = 0;
      k = k + 1;
      check(9, k, n);
    end
    check(10, n, 5);
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
    $finish;
  end
endmodule
