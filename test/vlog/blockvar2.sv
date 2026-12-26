module blockvar2;
  logic clk;
  always @(posedge clk) begin
    int a = 1;               // Warning
    automatic int b = 2;     // OK
    static int c = 3;        // OK
    int d;                   // OK
    for (int i = 0; i < 3; i++) begin  // OK
      int e = i;             // Warning
    end
  end
  initial begin
    int f = 5;               // OK
  end
endmodule
module automatic blockvar3;
  logic clk;
  always @(posedge clk) begin
    int a = 1;               // OK
  end
endmodule
