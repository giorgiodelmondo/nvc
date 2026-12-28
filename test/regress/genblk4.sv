// Names of generate blocks without a label: see 1800-2023 section 27.6
module gm; initial $display("%m"); endmodule
module genblk4;
  parameter P = 1;
  wire genblk2;
  if (P) gm a();                       // 1
  if (P) begin gm b(); end             // 2 is already used
  if (P) begin : nm gm c(); end        // 3
  genvar i;
  for (i = 0; i < 2; i = i + 1) begin wire [i:0] w; gm d(); if (P) gm e(); end
  if (P == 0) begin gm f(); end        // 5
  else if (P == 1) if (P > 5) gm g0(); else gm g();
  case (P)                             // 6
    0: ;
    1: case (P) 1: gm h(); endcase
  endcase
  if (P) begin if (P) begin gm k(); end if (P) gm l(); end
  generate
    for (i = 0; i < 1; i = i + 1) if (P) gm m();
    if (P) begin reg [3:0] r = 5; end
  endgenerate
  if (P) begin : in if (P) gm q(); end
  initial begin
    #2 $display("%0d %0d", genblk9.r, $bits(genblk4[1].w));
  end
endmodule
