`timescale 1ns / 1ps

// A system task which is registered by user code

module dpi9;
  import "DPI-C" function void dpi9_register();

  reg [11:0]        vec = 12'hb5x;
  reg [7:0]         mem [0:3];
  wire [3:0]        w = 4'b10zx;
  real              r = 1.0;
  reg signed [99:0] wide = 0;
  integer           i;
  integer           errors = 0;

  initial begin
    for (i = 0; i < 4; i = i + 1)
      mem[i] = 8'h11 * i;
    dpi9_register();
    #1;
    $dpi9_check(vec, 42, "abc", r, w, mem, vec + 1, 10.25, wide);
    #1;
    if (vec !== 12'hczf) begin
      $display("vec is %h", vec);
      errors = errors + 1;
    end
    if (mem[2] !== 8'hab || mem[1] !== 8'h11) begin
      $display("mem is %h %h", mem[1], mem[2]);
      errors = errors + 1;
    end
    if (r != 7.0 || wide != -1000) begin
      $display("r is %f, wide is %d", r, wide);
      errors = errors + 1;
    end
    $dpi9_ops(-vec, +vec, !vec, ~vec, &vec, ~&vec, |vec, ~|vec, ^vec, ~^vec,
              vec - 1, vec / 2, vec % 2);
    $dpi9_ops(vec == 1, vec != 1, vec === 1, vec !== 1, vec > 1, vec >= 1,
              vec < 1, vec <= 1, vec << 1, vec >> 1, vec + 1, vec * 2);
    $dpi9_ops(vec && 1, vec || 1, vec & 1, vec | 1, vec ^ 1, vec ~^ 1,
              vec ? 1 : 2, {vec, vec}, {2{vec}}, , vec <<< 1, vec >>> 1,
              vec ** 2);
    $display("%0d", $dpi9_int);
    $display("%0d", $dpi9_vec);
    $display("%0d errors", errors);
  end
endmodule
