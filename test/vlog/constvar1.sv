module constvar1;
  const int C = 7;
  const int D;
  always_comb begin
    const automatic int L = 1;
  end
  function automatic int f(input int x);
    const int L = 1;
    L = 2;
    L[1:0] += 1;
    return L;
  endfunction
  initial begin
    C = 8;
    C++;
    C <= 2;
  end
  assign C = 1;
endmodule
