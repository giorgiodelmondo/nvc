// Writes to parts of wide vectors that cross a 64-bit word
module vinsert2;
  reg [199:0] m, want;
  integer     errors, lo;

  task check(input integer line, input integer n, input [199:0] got,
             input [199:0] exp);
    if (got !== exp) begin
      $display("line %0d: %0d: got %h but expected %h", line, n, got, exp);
      errors = errors + 1;
    end
  endtask

  // Variables in blocks and subroutines are stored as packed vectors
  task test(input integer lo, input [199:0] init);
    reg [199:0] v, e;
    reg [39:0]  a;
    reg [69:0]  b;
    integer     i;
    begin
      a = 40'h8123456781;
      b = 70'h2a_1234_5678_9abc_def1;

      v = init;
      e = init;
      v[lo +: 40] = a;
      for (i = 0; i < 40; i = i + 1)
        e[lo + i] = a[i];
      check(`__LINE__, lo, v, e);

      v = init;
      e = init;
      v[lo +: 70] = b;
      for (i = 0; i < 70; i = i + 1)
        e[lo + i] = b[i];
      check(`__LINE__, lo, v, e);
      check(`__LINE__, lo, v[lo +: 70], b);

      v = init;
      e = init;
      v[lo +: 40] = 40'bx;
      for (i = 0; i < 40; i = i + 1)
        e[lo + i] = 1'bx;
      check(`__LINE__, lo, v, e);
    end
  endtask

  initial begin
    errors = 0;

    for (lo = 0; lo <= 130; lo = lo + 1) begin
      test(lo, 0);
      test(lo, {200{1'b1}});
      test(lo, {25{8'b10x1z001}});
    end

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
