// Many processes that are compiled at the same time, see threads1.sh
module worker #(parameter int K = 1) (input logic clk, output logic [63:0] y);
  logic [63:0] s = K;
  always @(posedge clk) begin
    for (int i = 0; i < 6; i++)
      s = ({s[62:0], s[63]} + 64'(i * K)) ^ 64'h1234_5678_9abc_def1;
  end
  assign y = s;
endmodule

module threads1;
  logic clk = 0;
  wire [63:0] y [0:63];
  for (genvar g = 0; g < 64; g++) begin : gw
    worker #(.K(g + 1)) u (.clk(clk), .y(y[g]));
  end
  initial begin
    repeat (5000) #1 clk = ~clk;
    if (^y[63] !== 1'bx) $display("PASS");
    $finish;
  end
endmodule
