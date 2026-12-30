// Logical implication and equivalence: see 1800-2023 section 11.4.7
module implies1;
  logic a, b, clk = 0;
  int fails = 0, nimp = 0, nequ = 0, nevents = 0;
  event ev;

  assert property (@(posedge clk) a -> b) else nimp++;
  assert property (@(posedge clk) a <-> b) else nequ++;

  always @(ev) nevents++;

  task check(input int line, input logic got, expect_);
    if (got !== expect_) begin
      $display("line %0d: got %b, expected %b", line, got, expect_);
      fails++;
    end
  endtask

  initial begin
    a = 0; b = 0;
    check(`__LINE__, a -> b, 1);
    check(`__LINE__, a <-> b, 1);
    a = 1;
    check(`__LINE__, a -> b, 0);
    check(`__LINE__, a <-> b, 0);
    check(`__LINE__, 1 -> 0 -> 0, 1);       // Right to left
    check(`__LINE__, a && b -> 0, 1);
    check(`__LINE__, a || b -> b, 0);
    b = 1'bx;
    check(`__LINE__, a -> b, 1'bx);
    check(`__LINE__, b -> a, 1);
    check(`__LINE__, 1'b0 -> b, 1);
    check(`__LINE__, b <-> a, 1'bx);
    check(`__LINE__, 4'd6 <-> 4'd1, 1);     // Both true
    check(`__LINE__, a < 2, 1);

    a = 0; b = 1;
    #1 clk = 1;                 // Only the equivalence fails
    #1 clk = 0; a = 1; b = 0;
    #1 clk = 1;                 // Both fail
    #1 clk = 0; b = 1;
    #1 clk = 1;
    #1 check(`__LINE__, nimp == 1, 1);
    check(`__LINE__, nequ == 2, 1);

    // Still triggers an event at the start of a statement
    -> ev;
    #1 -> ev;
    #1 if (a) -> ev;
    #1 check(`__LINE__, nevents == 3, 1);

    if (fails == 0) $display("PASSED");
  end
endmodule
