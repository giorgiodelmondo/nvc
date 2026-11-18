// A bare begin/end block directly inside a generate block or region is a
// generate block in IEEE 1364-2001 (Xilinx blk_mem_gen_v8_4.v uses it)

module genblk_bare1_sub #(parameter P = 0) (output o, output q, output n);
  generate if (P == 0) begin : g
    wire w;
    begin
      assign w = 1'b1;
      assign o = w;    // declared in the enclosing block
    end
  end
  endgenerate

  generate
    begin
      assign q = 1'b1;
    end
  endgenerate

  generate
    begin : named
      wire v;
      begin
        assign v = 1'b0;
        assign n = v;
      end
    end
  endgenerate
endmodule

module genblk_bare1;
  wire o0, q0, n0, o1, q1, n1;

  genblk_bare1_sub #(.P(0)) u0 (.o(o0), .q(q0), .n(n0));
  genblk_bare1_sub #(.P(1)) u1 (.o(o1), .q(q1), .n(n1));

  initial begin
    #1;
    if (o0 === 1'b1 && q0 === 1'b1 && n0 === 1'b0
        && o1 === 1'bz && q1 === 1'b1 && n1 === 1'b0)
      $display("PASSED");
    else begin
      $display("FAILED o0=%b q0=%b n0=%b o1=%b q1=%b n1=%b",
               o0, q0, n0, o1, q1, n1);
      $fatal;
    end
  end
endmodule
