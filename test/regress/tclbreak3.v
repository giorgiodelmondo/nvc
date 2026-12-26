module tclbreak3;
  reg clk = 0, rst = 0, d = 0;
  reg q, r;
  integer n = 0;

  initial begin
    #2 rst = 1;
    #1 rst = 0;
    repeat (4) begin
      #5 clk = 1;
      #5 clk = 0;
      d = ~d;
    end
  end

  always @(posedge clk)
    if (d)              // 17
      q <= d;           // 18

  always @(posedge clk or posedge rst) begin
    if (rst)            // 21
      r <= 0;
    else if (d)
      r <= 1;
    else
      r <= 0;
    n = n + 1;
  end

  always @(clk) begin
    case (clk)          // 31
      0: q <= 0;
      1: q <= 1;
    endcase
  end
endmodule
