// Zeros come in from the left when an unsigned constant is shifted
module shift4;
  parameter [63:0] P = 64'h8000_0000_0000_0001;
  reg  [63:0] a, b, c, d;
  reg  signed [63:0] e;
  reg         f;
  wire [63:0] w = ~64'd0 >> 48;

  initial begin
    a = 64'hf000_0000_0000_0000 >> 60;
    b = P >>> 4;
    c = {64{1'b1}} >> 63;
    d = ~64'd0 >> 64;
    e = 64'sh8000_0000_0000_0000 >>> 60;
    f = (64'h8000_0000_0000_0000 >> 63) == 64'd1;
    #1;
    if (a === 64'hf && b === 64'h0800_0000_0000_0000 && c === 64'd1 && d === 64'd0
        && e === -64'sd8 && f === 1'b1 && w === 64'hffff)
      $display("PASSED");
    else
      $display("FAILED %h %h %h %h %h %b %h", a, b, c, d, e, f, w);
  end
endmodule
