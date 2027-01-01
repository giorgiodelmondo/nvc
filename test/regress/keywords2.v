// Only the words of configurations are removed by "1364-2001-noconfig"
`begin_keywords "1364-2001-noconfig"
module keywords2;
  localparam N = 3;
  reg cell, design;
  wire [N-1:0] w;
  genvar i;
  generate
    for (i = 0; i < N; i = i + 1) begin : g
      assign w[i] = i[0];
    end
  endgenerate
  initial begin
    cell = 1; design = 0;
    #1 if (w === 3'b010 && cell && !design) $display("PASSED");
    else $display("FAILED");
  end
endmodule
`end_keywords
