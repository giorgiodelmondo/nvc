// The operands of logical operators are self-determined
module vlogical1;
  reg [3:0]         a, b;
  reg signed [3:0]  s;
  reg [7:0]         w;
  integer           errors;

  task check(input integer line, input got, input want);
    if (got !== want) begin
      $display("line %0d: got %b but expected %b", line, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;
    a = 4'hf;
    b = 4'h1;
    s = -8;
    w = 8'h01;

    check(`__LINE__, (a + b) && w, 0);
    check(`__LINE__, w && (a + b), 0);
    check(`__LINE__, (a + b) || 8'd0, 0);
    check(`__LINE__, 32'd0 || ~a, 0);
    check(`__LINE__, ~a && 32'd1, 0);
    check(`__LINE__, (b << 4) || w[7:1], 0);
    check(`__LINE__, w[7:1] || (s + s), 0);
    check(`__LINE__, (a + b + 5'd0) && w, 1);
    check(`__LINE__, (a + b) || 100'd0, 0);
    check(`__LINE__, w && 100'd1, 1);
    check(`__LINE__, 4'bx0x0 || w, 1);
    check(`__LINE__, 4'bx0x0 && w, 1'bx);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
