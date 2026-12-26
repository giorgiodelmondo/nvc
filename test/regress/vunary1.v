// Reduction, logical, and arithmetic operators with unknown bits
module vunary1;
  reg [7:0]    n;
  reg [99:0]   w;
  reg [15:0]   r;
  reg [127:0]  q;
  integer      errors;

  task check1(input integer line, input got, input want);
    if (got !== want) begin
      $display("line %0d: got %b but expected %b", line, got, want);
      errors = errors + 1;
    end
  endtask

  task check(input integer line, input [127:0] got, input [127:0] want);
    if (got !== want) begin
      $display("line %0d: got %b but expected %b", line, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;

    n = 8'b1x000001;
    r = -n;
    check(`__LINE__, r, {16{1'bx}});
    check(`__LINE__, {-n}, 8'bxxxxxxxx);
    n = 8'bz0000000;
    check(`__LINE__, {-n}, 8'bxxxxxxxx);
    n = 8'h03;
    check(`__LINE__, {-n}, 8'hfd);

    w = 0;
    w[99] = 1;
    w[0] = 1'bx;
    check1(`__LINE__, |w, 1);
    check1(`__LINE__, ~|w, 0);
    check1(`__LINE__, &w, 0);
    check1(`__LINE__, ~&w, 1);
    check1(`__LINE__, ^w, 1'bx);
    check1(`__LINE__, !w, 0);
    q = -w;
    check(`__LINE__, q, {128{1'bx}});

    w = 100'bz;
    check1(`__LINE__, |w, 1'bx);
    check1(`__LINE__, &w, 1'bx);
    check1(`__LINE__, !w, 1'bx);

    w = {100{1'b1}};
    check1(`__LINE__, &w, 1);
    w[70] = 1'bz;
    check1(`__LINE__, &w, 1'bx);
    w[80] = 1'b0;
    check1(`__LINE__, &w, 0);

    w = 0;
    check1(`__LINE__, |w, 0);
    check1(`__LINE__, !w, 1);
    w[70] = 1'bx;
    check1(`__LINE__, |w, 1'bx);
    check1(`__LINE__, !w, 1'bx);

    q = 0;
    q[127] = 1'bx;
    check1(`__LINE__, |q, 1'bx);
    check1(`__LINE__, &q, 0);
    q[64] = 1;
    check1(`__LINE__, |q, 1);
    check1(`__LINE__, !q, 0);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
