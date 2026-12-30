// Arguments of macros after an operator and in strings on several lines:
// see 1800-2023 section 22.5.1
`define CLK the_clock
`define FF(q, d, __clk = `CLK, __rst_n = the_reset) \
  /* names with an underscore after an operator */ \
  always_ff @(posedge (__clk) or negedge (__rst_n)) begin \
    if (!__rst_n) q <= '0; \
    else q <= (d); \
  end
`define NOT(_x) ~_x
`define SHOW(fmt, value) $sformatf(fmt, value)
`define TEXT "first, (second\
 third"

module macro9;
  logic the_clock = 0, the_reset = 1;
  logic [3:0] count, inv;
  int fails = 0;

  `FF(count, count + 4'd1)
  assign inv = `NOT(count);

  task check(input int line, string got, expect_);
    if (got != expect_) begin
      $display("line %0d: got '%s', expected '%s'", line, got, expect_);
      fails++;
    end
  endtask

  initial begin
    #1 the_reset = 0;
    #1 the_reset = 1;
    repeat (6) #1 the_clock = ~the_clock;
    #1;
    check(`__LINE__, `SHOW("%0d", count), "3");
    check(`__LINE__, `SHOW("%0d", inv), "12");
    check(`__LINE__, `SHOW("a \"b, c\" )%0d", 5), "a \"b, c\" )5");
    check(`__LINE__, `SHOW("one,\
 two %0d", 6), "one, two 6");
    check(`__LINE__, `SHOW("\\%0d\\", 7), "\\7\\");
    check(`__LINE__, `TEXT, "first, (second third");

    if (fails == 0) $display("PASSED");
  end
endmodule
