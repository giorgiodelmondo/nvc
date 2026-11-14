module vwavemem2;
  reg [7:0] m [0:3];
  reg [7:0] plain;

  initial begin
    m[0] = 8'h12;
    plain = 8'h34;
    #1 m[1] = 8'h56;
    $display("PASSED");
  end
endmodule
