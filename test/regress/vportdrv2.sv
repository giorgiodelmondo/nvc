// An input port with a driver in the module is an inout port
module vportdrv2_sub (input a, input [1:0] b, output y);
  assign (pull0, pull1) a = 1'b1;
  buf (b[1], a);
  assign y = a;
endmodule

module vportdrv2;
  wire       n;
  wire [1:0] b;
  reg        en = 1'b0, r = 1'b0;
  wire       y1, y2;

  assign n = en ? 1'b0 : 1'bz;
  assign b[0] = 1'b0;

  vportdrv2_sub u1 (n, b, y1);
  vportdrv2_sub u2 (.a(r), .b(2'bz0), .y(y2));

  initial begin
    #1;
    if (n !== 1'b1 || y1 !== 1'b1 || b !== 2'b10)
      $display("FAILED 1 %b %b %b", n, y1, b);
    en = 1'b1;
    #1;
    if (n !== 1'b0 || y1 !== 1'b0 || b !== 2'b00)
      $display("FAILED 2 %b %b %b", n, y1, b);
    if (r !== 1'b0 || y2 !== 1'b0)
      $display("FAILED 3 %b %b", r, y2);
    $display("PASSED");
  end
endmodule
