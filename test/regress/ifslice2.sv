// The elements of a slice of an array of interfaces are connected in the
// order in which the slice is written

interface intf #(parameter N = 0) ();
  int id = -1;
endinterface

module sub(intf a[2], output int x, y);
  assign x = a[0].id;
  assign y = a[1].id;
endmodule

// A name declared after .* is not visible for a port with a default value
module late(input wire value = 1'b0, output wire result);
  assign result = value;
endmodule

module ifslice2;
  intf u[3:0] ();
  int x0, y0, x1, y1;
  sub s0(.a(u[2:1]), .x(x0), .y(y0));
  sub s1(.a(u[1:2]), .x(x1), .y(y1));

  for (genvar i = 0; i < 4; i++)
    initial u[i].id = i;

  wire result;
  late l(.result(result), .*);
  wire value = 1'b1;

  initial begin
    #1;
    if (x0 === 2 && y0 === 1 && x1 === 1 && y1 === 2 && result === 1'b0)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d %0d %b", x0, y0, x1, y1, result);
  end
endmodule
