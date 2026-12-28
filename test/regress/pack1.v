// Conversion between signal bytes and packed values for every width up
// to one word: run often enough to use compiled code
module pack1;
  reg clk = 0;
  integer errors = 0;
  integer total = 0;

  genvar i;
  generate for (i = 1; i <= 70; i = i + 1) begin : g
    pack1_sub #(i) u(clk);
  end endgenerate

  initial begin
    repeat (600) #1 clk = ~clk;
    #1;
    if (errors == 0 && total == 70 * 300) $display("PASSED");
    else $display("FAILED %0d %0d", errors, total);
  end
endmodule

module pack1_sub #(parameter N = 1) (input clk);
  reg [N-1:0] a = 0, b, c;
  reg [N-1:0] sum;
  wire [N-1:0] w = a;
  reg [127:0] r;
  reg bad;
  integer k;

  // One bit at a time: does not use the conversion of vectors
  function check(input dummy);
    begin
      check = 0;
      for (k = 0; k < N; k = k + 1)
        if (a[k] !== r[k] || b[k] !== r[k]) check = 1;
    end
  endfunction

  always @(posedge clk) begin
    // Random values with x and z
    r = {$random, $random, $random, $random};
    r = (r & {$random, $random, $random, $random})
        | ({128{1'bx}} & {128{r[3]}} & {$random, $random, $random, $random});
    for (k = 0; k < N; k = k + 1)
      if (r[(k * 7) % 128] === 1'b1 && r[(k * 5) % 128] === 1'b0) r[k] = 1'bz;
    a = r[N-1:0];
    b = a;
    c = ~a;
    bad = check(0) || b !== r[N-1:0];
    for (k = 0; k < N; k = k + 1)
      if (c[k] !== ~r[k]) bad = 1;
    if (bad) pack1.errors = pack1.errors + 1;
    pack1.total = pack1.total + 1;
  end

  always @(negedge clk)
    if (w !== a) pack1.errors = pack1.errors + 1;
endmodule
