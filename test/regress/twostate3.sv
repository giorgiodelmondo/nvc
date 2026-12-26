// Unknown bits in expressions assigned to wider two-state variables
module twostate3;
  logic signed [3:0] a;
  logic signed [7:0] b;
  bit signed [30:0]  c;
  bit signed [0:31]  r;
  bit [15:0]         h;
  byte               y;
  int                i;

  always_comb c = ~a;

  function int neg(logic signed [7:0] n);
    return -n;
  endfunction

  task automatic check(int line, int got, int want);
    if (got !== want) begin
      $display("FAILED: line %0d: got %b but expected %b", line, got, want);
      $finish;
    end
  endtask

  initial begin
    a = 4'bz0x1;
    b = 8'b010x11zx;
    #1;
    check(`__LINE__, c, 3'b100);
    r = -b;
    check(`__LINE__, r, 0);
    r = '1;
    r[0:31] = -b;
    check(`__LINE__, r, 0);
    i <= ~b;
    #1;
    check(`__LINE__, i, 32'hffffffa0);
    check(`__LINE__, neg(b), 0);
    i = +b;
    check(`__LINE__, i, 8'b01001100);
    h = ~8'b1x;
    check(`__LINE__, h, 16'hfffc);
    y = -2'sbx1;
    check(`__LINE__, y, 0);
    b = 8'b11111011;
    i = -b;
    check(`__LINE__, i, 5);
    $display("PASSED");
    $finish;
  end
endmodule
