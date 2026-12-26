// Expressions in case items are part of the sensitivity list
module vsens2;
  reg [2:0]  r;
  reg [1:0]  y;
  reg [3:0]  a, b, z;
  integer    i, errors;

  always @* begin
    case (1'b1)
      r[0]:    y = 1;
      r[1]:    y = 2;
      default: y = 0;
    endcase
  end

  always @(*)
    casez (4'd5)
      a, b + 4'd1: z = 1;
      default:     z = 0;
    endcase

  initial begin
    errors = 0;
    for (i = 0; i < 32; i = i + 1) begin
      r = i;
      a = i;
      b = i / 2;
      #1;
      if (y !== (r[0] ? 1 : r[1] ? 2 : 0)) begin
        $display("%0d: y = %0d", i, y);
        errors = errors + 1;
      end
      if (z !== (a == 5 || b == 4)) begin
        $display("%0d: z = %0d", i, z);
        errors = errors + 1;
      end
    end

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
