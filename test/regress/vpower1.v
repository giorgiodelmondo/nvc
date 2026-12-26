// Power operator with negative and self-determined exponents
module vpower1;
  reg signed [7:0]   a;
  reg signed [3:0]   n;
  reg [7:0]          u;
  reg [15:0]         e;
  reg signed [79:0]  w;
  reg signed [15:0]  s;

  task check(input integer line, input [79:0] got, input [79:0] want);
    if (got !== want) begin
      $display("FAILED: line %0d: got %h but expected %h", line, got, want);
      $finish;
    end
  endtask

  initial begin
    a = 3;
    u = 3;
    n = -1;
    e = 300;
    s = a ** n;
    check(`__LINE__, {s}, 0);
    s = u ** n;
    check(`__LINE__, {s}, 0);
    a = -1;
    s = a ** n;
    check(`__LINE__, {s}, 16'hffff);
    n = -2;
    s = a ** n;
    check(`__LINE__, {s}, 1);
    a = 1;
    s = a ** n;
    check(`__LINE__, {s}, 1);
    a = 0;
    s = a ** n;
    check(`__LINE__, {s}, 16'hx);
    u = 8'hff;
    s = u ** n;
    check(`__LINE__, {s}, 0);
    a = -3;
    s = a ** 2'd3;
    check(`__LINE__, {s}, 16'hffe5);
    w = a ** 3;
    check(`__LINE__, {w}, {{72{1'b1}}, 8'he5});
    w = 0;
    w = w ** n;
    check(`__LINE__, {w}, 80'hx);
    w = -1;
    w = w ** n;
    check(`__LINE__, {w}, 1);
    u = 3;
    check(`__LINE__, {u ** e}, 113);
    check(`__LINE__, $bits(u ** e), 8);
    s = 2 ** 10;
    check(`__LINE__, {s}, 1024);
    $display("PASSED");
    $finish;
  end
endmodule
