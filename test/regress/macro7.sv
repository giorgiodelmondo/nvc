// Directives in the text of a macro and names of macros that are given by
// an argument or by another macro
`define TRACE_ON
`define LOG(x) \
`ifdef TRACE_ON \
  n = n + x; \
`else \
  n = n - x; \
`endif

`define IF_DEF(name, yes, no) \
  `ifdef name \
    yes \
  `elsif TRACE_ON \
    no \
  `endif

`define SET(name, value) \
  `undef name \
  `define name value

`define TWICE(x) (x * 2)
`define THRICE(x) (x * 3)
`define APPLY(m, x) `m(x)
`define ALIAS `TWICE
`define ALIAS2 `ALIAS
`define PICK(sel) `sel

`SET(WIDTH, 5)

module macro7;
  int n = 0, errors = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %0d /= %0d", `__LINE__, got, want); end

  initial begin
    `LOG(3)
    `CHECK(n, 3)
`undef TRACE_ON
    `LOG(1)
    `CHECK(n, 2)
`define TRACE_ON 1
    `IF_DEF(WIDTH, n = 10;, n = 20;)
    `CHECK(n, 10)
    `IF_DEF(NO_SUCH, n = 10;, n = 20;)
    `CHECK(n, 20)
    `CHECK(`WIDTH, 5)
    `SET(WIDTH, 7)
    `CHECK(`WIDTH, 7)
    `CHECK(`APPLY(TWICE, 4), 8)
    `CHECK(`APPLY( THRICE , 4), 12)
    `CHECK(`ALIAS(4), 8)
    `CHECK(`ALIAS2 (5) + 1, 11)
    `CHECK(`PICK(THRICE)(`ALIAS(2)), 12)
    if (errors == 0) $display("PASSED");
    $finish;
  end
endmodule
