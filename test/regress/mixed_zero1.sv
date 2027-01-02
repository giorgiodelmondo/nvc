// Procedures which wait for a change of an input port
module zsub(input a, input [3:0] v, input var logic r,
            output reg y1, output reg [3:0] y2, output reg y3, output reg y4,
            output int edges, output int changes);
  initial begin
    edges = 0;
    changes = 0;
  end
  always @(a) y1 = a;
  always @* y2 = ~v;
  always @(posedge a) y3 = 1'b1;
  always @(r) y4 = r;
  always @(posedge a) edges = edges + 1;
  always @(a) changes = changes + 1;
endmodule
