// Unknown values and out-of-range selects wider than 64 bits
module vunknown1;
  reg [99:0]    a;
  reg [79:0]    v;
  reg [127:0]   r;
  reg [69:0]    mem [0:1];
  integer       errors, i;

  task check(input integer line, input [127:0] got, input [127:0] want);
    if (got !== want) begin
      $display("line %0d: got %b but expected %b", line, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;
    a = {100{1'b1}};
    v = {80{1'b1}};
    mem[0] = 0;

    i = 100;
    r = a[i +: 70];
    check(`__LINE__, r, {70{1'bx}});
    i = 90;
    r = a[i +: 70];
    check(`__LINE__, r, {{60{1'bx}}, 10'h3ff});
    i = 1'bx;
    r = a[i +: 70];
    check(`__LINE__, r, {70{1'bx}});
    i = -20;
    r = a[i +: 80];
    check(`__LINE__, r, {{60{1'b1}}, {20{1'bx}}});
    i = 5;
    r = mem[i];
    check(`__LINE__, r, {70{1'bx}});
    i = 1'bx;
    check(`__LINE__, {v << i}, {80{1'bx}});

    begin : block
      reg [99:0] b;
      b = a;
      i = 100;
      r = b[i +: 70];
      check(`__LINE__, r, {70{1'bx}});
      i = 90;
      r = b[i +: 70];
      check(`__LINE__, r, {{60{1'bx}}, 10'h3ff});
    end

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
