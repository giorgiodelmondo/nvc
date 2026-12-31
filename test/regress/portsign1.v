// A port is signed if either of its declarations is
module sub1(in0, in1, out);
  input [7:0]   in0, in1;
  output [15:0] out;
  wire signed [7:0]  in0, in1;
  wire signed [15:0] out;
  assign out = in0 * in1;
endmodule

module sub2(in0, in1, out);
  input signed [7:0]   in0, in1;
  output signed [15:0] out;
  wire [7:0] in0, in1;
  reg [15:0] out;
  always @* out = in0 * in1;
endmodule

module portsign1;
  reg [7:0]   a = 8'd2, b = 8'hff;
  wire [15:0] x, y;

  sub1 u1(a, b, x);
  sub2 u2(a, b, y);

  initial #1 begin
    if (x !== 16'hfffe) begin $display("FAILED x=%h", x); $finish(1); end
    if (y !== 16'hfffe) begin $display("FAILED y=%h", y); $finish(1); end
    $display("PASSED");
  end
endmodule
