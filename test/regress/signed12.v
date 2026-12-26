// Signed literals with an unknown sign bit
module signed12;
  reg [15:0]        r;
  reg [99:0]        w;
  reg [7:0]         u;
  integer           errors;

  task check(input integer line, input [99:0] got, input [99:0] want);
    if (got !== want) begin
      $display("line %0d: got %b but expected %b", line, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;
    u = 0;

    r = 4'sbx001;
    check(`__LINE__, r, 16'bxxxxxxxxxxxxx001);
    r = 4'sbz001;
    check(`__LINE__, r, 16'bzzzzzzzzzzzzz001);
    r = 4'sbx001 | u;
    check(`__LINE__, r, 16'b000000000000x001);
    r = u | 4'sbz001;
    check(`__LINE__, r, 16'b000000000000x001);
    w = u | 4'sbx001;
    check(`__LINE__, w, 100'bx001 & 100'hf);
    w = 70'sbx & 100'hffffffffffffffffffffffff;
    check(`__LINE__, w, {{30{1'b0}}, {70{1'bx}}});
    check(`__LINE__, 4'sbx001 === (u | 4'bx001), 1);
    check(`__LINE__, 8'b0000x001 === 4'sbx001, 1);

    // Unsized literals are extended if the first digit is unknown
    w = 'hx;
    check(`__LINE__, w, {100{1'bx}});
    w = 'bz01 | u;
    check(`__LINE__, w, {{92{1'bx}}, 8'bxxxxxx01});
    w = 32'hx;
    check(`__LINE__, w, {{68{1'b0}}, {32{1'bx}}});
    check(`__LINE__, w[99:32] === 'hx, 0);
    r = -1;
    check(`__LINE__, ($signed(r[3:0]) + 'bx0) === 'bx, 1);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
