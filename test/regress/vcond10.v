// Z bits in both operands are X if the condition is unknown, see 1364-2005
// table 5-21
module vcond10;
  reg         c;
  reg [3:0]   a, b, r;
  reg [99:0]  wa, wb, wr;

  initial begin
    a = 4'b01xz;
    b = 4'b01zz;
    wa = {4'b01xz, 92'bz, 4'b01xz};
    wb = {4'b01zz, 92'bz, 4'b01zz};
    c = 1'bx;
    r = c ? a : b;
    if (r !== 4'b01xx) begin
      $display("FAILED: got %b", r);
      $finish;
    end
    wr = c ? wa : wb;
    if (wr !== {4'b01xx, 92'bx, 4'b01xx}) begin
      $display("FAILED: got %b", wr);
      $finish;
    end
    c = 1'b1;
    r = c ? a : b;
    wr = c ? wa : wb;
    if (r !== a || wr !== wa) begin
      $display("FAILED: got %b %b", r, wr);
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
