// Value of the input ports which are not connected
`unconnected_drive pull1
module up(input x, input [3:0] y, output z, w);
  assign z = x;
  assign w = &y;
endmodule
`unconnected_drive pull0
module down(input x, input [3:0] y, output z, w);
  assign z = x;
  assign w = ~|y;
endmodule
`nounconnected_drive
module float(input x, input [3:0] y, output z, w);
  assign z = x;
  assign w = &y;
endmodule

module unconn1;
  wire [4:0] z, w;
  up    u1(.z(z[0]), .w(w[0]));
  down  u2(.x(), .y(), .z(z[1]), .w(w[1]));
  float u3(.x(), .y(), .z(z[2]), .w(w[2]));
  up    u4(, , z[3], w[3]);
  up    u5(1'b0, 4'b0, z[4], w[4]);
  initial
    #1 if (z === 5'b01z01 && w === 5'b01x11)
      $display("PASSED");
    else
      $display("FAILED %b %b", z, w);
endmodule
