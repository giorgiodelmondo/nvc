// Short circuit evaluation where the left operand is unknown
module vlogical2;
  reg [3:0]  a;
  integer    errors, calls;

  function [3:0] f(input [3:0] x);
    begin
      calls = calls + 1;
      f = x;
    end
  endfunction

  task check(input integer line, input got, input want, input integer n);
    begin
      if (got !== want || calls != n) begin
        $display("line %0d: got %b but expected %b; %0d calls", line, got,
                 want, calls);
        errors = errors + 1;
      end
      calls = 0;
    end
  endtask

  initial begin
    errors = 0;
    calls = 0;

    a = 4'b0x00;
    check(`__LINE__, a && f(1), 1'bx, 1);
    check(`__LINE__, a && f(0), 1'b0, 1);
    check(`__LINE__, a || f(1), 1'b1, 1);
    check(`__LINE__, a || f(0), 1'bx, 1);
    a = 4'b0x10;
    check(`__LINE__, a && f(1), 1'b1, 1);
    check(`__LINE__, a && f(4'bz000), 1'bx, 1);
    check(`__LINE__, a || f(1), 1'b1, 0);
    a = 0;
    check(`__LINE__, a && f(1), 1'b0, 0);
    check(`__LINE__, a || f(1), 1'b1, 1);
    check(`__LINE__, 0.0 && f(1), 1'b0, 0);
    check(`__LINE__, 1.5 && f(1), 1'b1, 1);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
