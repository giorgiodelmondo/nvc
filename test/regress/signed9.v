// Signed literals are not sign-extended in an unsigned expression
module signed9;
  reg [7:0] u = 8'h01;
  reg [7:0] r;
  initial begin
    r = u + 4'sb1000;
    if (r !== 8'h09) $fatal(1, "%h != 09", r);
    r = u | 2'sb11;
    if (r !== 8'h03) $fatal(1, "%h != 03", r);
    if (8'h08 != 4'sb1000) $fatal(1, "comparison");
    r = 4'sb1000;
    if (r !== 8'hf8) $fatal(1, "%h != f8", r);
    r = 8'sh01 + 4'sb1000;
    if (r !== 8'hf9) $fatal(1, "%h != f9", r);
    $display("PASSED");
  end
endmodule
