// Parameters which are set in the module itself, by a path which starts with
// its own name and by an empty named assignment
package p;
  parameter D = 3;
endpackage

module leaf #(parameter A = 1, parameter B = 2) (output int y);
  parameter C = 4;
  assign y = A * 100 + B * 10 + C;
endmodule

module paramset1;
  int errors = 0;
  int y0, y1, y2;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  parameter K = 1;
  defparam K = 8;
  defparam paramset1.u1.B = 5;

  // An object in a generate block gives the size of a declaration
  if (K > 1) begin : g
    wire [6:0] w;
  end
  wire [$bits(g.w)-1:0] x = '1;
  localparam W = $bits(g.w);

  leaf #(.A(), .B(3)) u0(y0);
  leaf #(7) u1(y1);
  leaf #(.A(), .B(), .A(2)) u2(y2);

  initial begin
    #p::D;
    `CHECK($time, 64'd3)
    `CHECK(K, 8)
    `CHECK(y0, 134)
    `CHECK(y1, 754)
    `CHECK(y2, 224)
    `CHECK(x, 7'h7f)
    `CHECK(W, 7)
    if (errors == 0) $display("PASSED");
  end
endmodule
