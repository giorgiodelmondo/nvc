// Everything in the expansion of a macro has the same location
`define SIGNAL(name, value) \
  logic name; \
  logic unused_``name; \
  assign name = (value); \
  assign unused_``name = name; \
  always @* if (name) seen_a = 1; \
  always @* if (!name) seen_b = 1;

`define COUNT \
  begin : one static int n = 1; n++; r = n; end \
  begin : two static int n = 5; n++; r = r * 100 + n; end

module macro10;
  logic a = 0, b = 0;
  int r;
  logic seen_a = 0, seen_b = 0;

  `SIGNAL(either, a | b)

  initial begin
    repeat (2) begin `COUNT end
    #1 if (r != 307) $display("FAILED %0d", r);
    if (either !== 0 || unused_either !== 0 || seen_a !== 0 || seen_b !== 1)
      $display("FAILED %b %b", either, unused_either);
    b = 1;
    #1 if (either !== 1 || unused_either !== 1 || seen_a !== 1)
      $display("FAILED %b %b", either, unused_either);
    else if (r == 307) $display("PASSED");
  end
endmodule
