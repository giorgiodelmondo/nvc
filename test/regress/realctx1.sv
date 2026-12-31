// Operands of an operator with a real operand are self-determined
module realctx1;
  reg [1:0] src; reg [2:0] dst; integer isrc; reg one; reg [3:0] mem[3:0]; reg [1:0] ad; reg [3:0] dm; reg [2:0] ff;
  real r; reg [7:0] a = 255, b = 255; reg signed [3:0] n = 7;
  initial begin
    assign dst = src; src = 2'b01; #1 $display("%b (001)", dst); src = 2'b10; #1 $display("%b (010)", dst);
    assign one = isrc; isrc = 1; #1 $display("%b (1)", one);
    assign dm = mem[ad]; ad = 1; mem[1] = 2; #0 $display("%d (2)", dm);
    force ff = src; #1 $display("%b (010)", ff); src = 1; #1 $display("%b (001)", ff);
    r = 254.0; $display("%b (1)", (a + b) == r); r = 0.5; r += (n + 4'sd1); $display("%f (-7.5)", r);
    r = 1.0; r = r + (a + b); $display("%f (255)", r); r = (a + b); $display("%f (510 or 254)", r);
    r = 2.0; $display("%f (508)", r * (a + b)); $display("%b", (a+b) < r + 253.0);
    r = r ? (a+b) : 1.0; $display("%f", r);
  end
endmodule
