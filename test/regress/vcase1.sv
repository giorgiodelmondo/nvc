// The case expression and all item expressions are extended to the width
// of the longest: IEEE 1800-2023 section 12.5
module vcase1;
  logic [3:0] a = 4'hf, b = 4'h1;
  logic signed [3:0] n = -1;
  integer i;
  real r = 2.0;

  initial begin
    case (a + b)
      8'h10:   i = 1;
      4'h0:    i = 2;
      default: i = 3;
    endcase
    if (i != 1) $fatal(1, "a + b in the case expression: %0d", i);

    case (5'd16)
      a + b:   i = 1;
      default: i = 2;
    endcase
    if (i != 1) $fatal(1, "a + b in an item: %0d", i);

    case (n)
      8'sd15:  i = 1;
      -8'sd1:  i = 2;
      default: i = 3;
    endcase
    if (i != 2) $fatal(1, "signed: %0d", i);

    case (n)
      8'hff:   i = 1;
      8'h0f:   i = 2;
      default: i = 3;
    endcase
    if (i != 2) $fatal(1, "unsigned: %0d", i);

    case (r)
      -2'sd1:  i = 1;
      2:       i = 2;
      default: i = 3;
    endcase
    if (i != 2) $fatal(1, "real: %0d", i);

    case (3)
      r + 1:   i = 1;
      default: i = 2;
    endcase
    if (i != 1) $fatal(1, "real item: %0d", i);
    $display("PASSED");
  end
endmodule
