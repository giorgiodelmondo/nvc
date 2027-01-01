// Names in a bare begin/end block inside a generate region
module genblk_bare2_sub;
  reg [7:0] r;
  initial r = 8'd0;
endmodule

module genblk_bare2;
  parameter P = 1;
  genvar i;

  generate
    begin : first
      if (P) genblk_bare2_sub u();    // first.genblk1.u
      for (i = 0; i < 2; i = i + 1)
        genblk_bare2_sub u();         // first.genblk2[i].u
    end
    wire after = 1'b1;
  endgenerate

  generate
    begin                             // Not a scope
      if (P) begin : x
        genblk_bare2_sub u();
      end
      wire [3:0] w = 4'd6;
    end
  endgenerate

  // The blocks with a name from "begin" alone are not counted
  generate if (P) genblk_bare2_sub u(); endgenerate    // genblk2.u

  initial begin
    #1;
    first.genblk1.u.r = 8'd1;
    first.genblk2[0].u.r = 8'd2;
    first.genblk2[1].u.r = 8'd3;
    x.u.r = 8'd4;
    genblk2.u.r = 8'd5;
    #1;
    if (first.genblk1.u.r === 8'd1 && first.genblk2[0].u.r === 8'd2
        && first.genblk2[1].u.r === 8'd3 && x.u.r === 8'd4 && genblk2.u.r === 8'd5
        && w === 4'd6 && after === 1'b1)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
