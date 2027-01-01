// Large and negative counts of a repeat event control
module ncrepeat1;
  event e;
  reg [31:0] top = 32'h80000001;
  reg [63:0] wide = 64'h8000000000000001;
  reg [70:0] wider = 71'h40_0000_0000_0000_0002;
  int minus = -1;
  reg [3:0] unknown = 'x;
  byte unsigned b = 200;
  bit [6:0] q = 0;
  bit ok = 1;
  initial begin
    q[0] <= repeat (top) @e 1;
    q[1] <= repeat (wide) @e 1;
    q[2] <= repeat (wider) @e 1;
    q[3] <= repeat (minus) @e 1;
    q[4] <= repeat (unknown) @e 1;
    q[5] <= repeat (2) @e 1;
    q[6] <= repeat (b) @e 1;
    #1 if (q != 7'b0011000) ok = 0;
    repeat (3) #1 ->e;
    #1 if (q != 7'b0111000) ok = 0;
    repeat (196) #1 ->e;
    #1 if (q != 7'b0111000) ok = 0;
    #1 ->e;
    #1 if (q != 7'b1111000) ok = 0;
    if (ok)
      $display("PASSED");
    else
      $display("FAILED %b", q);
  end
endmodule
