module vdescribe1_sub(input a, output [3:0] y);
  wire n;
  assign n = a;
  assign y = {4{n}};
endmodule

module vdescribe1;
  reg        r = 1'b0;
  wire [3:0] y;
  tri1 [7:0] t;
  reg  [7:0] mem [0:3];
  integer    k;
  real       x;

  vdescribe1_sub u (.a(r), .y(y));
endmodule
