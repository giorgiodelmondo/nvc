// The name of an escaped instance looks like the path of another one
module escval #(parameter V = 0) (output [3:0] q);
  reg [3:0] r = V;
  assign q = r;
endmodule

module escouter(output [3:0] q);
  escval #(3) b(q);
  if (1) begin : g
    wire [3:0] w;
    escval #(4) c(w);
  end
endmodule

module escinst1;
  wire [3:0] x, y, z;
  escouter a(x);
  escval #(5) \a.b (y);
  if (1) begin : \a.g
    escval #(6) c(z);
  end
  initial begin
    #1;
    if (x === 3 && y === 5 && z === 6 && a.b.r === 3 && a.g.w === 4)
      $display("PASSED");
    else
      $display("FAILED %0d %0d %0d %0d", x, y, z, a.g.w);
  end
endmodule
