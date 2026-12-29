// Ports connected to a part of a vector are visible in the instance
module port_alias2_leaf(input wire [3:0] p, input wire b, input wire [7:0] w,
                        input wire [1:0] n);
endmodule

module port_alias2_sub(input wire [7:0] v, output wire [3:0] o);
  assign o = v[3:0] ^ 4'd5;
  port_alias2_leaf lf(.p(v[5:2]), .b(v[1]), .w(v), .n({v[7], v[0]}));
endmodule

module port_alias2;
  reg  [7:0] a = 0;
  wire [7:0] y;
  wire [3:0] m [0:1];
  assign m[0] = a[3:0], m[1] = a[7:4];
  port_alias2_sub u(.v(a), .o(y[7:4]));
  port_alias2_leaf k(.p(m[1]), .b(m[0][0]), .w({m[1], m[0]}), .n(m[1][2:1]));
  assign y[3:0] = 0;
  initial begin #1 a = 8'hd7; #1 a = 8'hd6; #1 a = 8'h50; #1 $finish; end
endmodule
