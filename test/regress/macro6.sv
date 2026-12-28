// Comments and new lines in macro usages and definitions
`define SUM3(a, b, c) (a + b + c)
`define QUOTED(f) `"f`"
`define CHECK(got, want) \
  // Counts the errors \
  if ((got) !== (want)) begin \
    /* a block comment \
       on two lines */ \
    errors++; // one more \
    $display("FAILED %0d: %0d /= %0d", `__LINE__, got, want); \
  end

`ifdef NOT_DEFINED
`define IGNORED \
  // not here \
  `include "missing"
`endif

module macro6;
  int errors = 0, line;

  initial begin
    `CHECK(`SUM3(1,
                 2,   // the second, with a comma ) and a parenthesis
                 3), 6)
    `CHECK(`SUM3(1 /* one */, /* two
              lines */ 2, `SUM3(1,
        1, 1)), 6)
    line = `SUM3(
      `__LINE__, 0,
      0
    ); `CHECK(line, 32)
    `CHECK(`__LINE__, 33)
    if (errors == 0) $display("PASSED");
    $finish;
  end
endmodule
