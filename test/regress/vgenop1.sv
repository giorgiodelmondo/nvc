// Assignment operators in generate loops and calls from generate loops
// to functions which are declared later
module vgenop1;
  int errors = 0;
  wire [31:0] y [0:9];

  for (genvar i = 1; i < 10; i += 3) begin : up
    assign y[i] = f(i);
  end

  for (genvar i = 8; i > 0; i >>= 2) begin : down
    assign y[i] = 32'(100 + i);
  end

  for (genvar i = 9; i > 8; i -= 1) begin : last
    assign y[i] = 7;
  end

  function automatic int f(input int x);
    return x * 10;
  endfunction

  initial begin
    #1;
    if (y[4] !== 40) errors++;
    if (y[7] !== 70) errors++;
    if (y[8] !== 108) errors++;
    if (y[2] !== 102) errors++;
    if (y[9] !== 7) errors++;
    if (y[3] !== 'z) errors++;
    if (errors == 0) $display("PASSED"); else $display("FAILED %0d", errors);
  end
endmodule
