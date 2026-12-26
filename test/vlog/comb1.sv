module comb1;
  logic a, b;
  always_comb a = 1;   // OK
  always @* b = 1;     // Warning
endmodule
