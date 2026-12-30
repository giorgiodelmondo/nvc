module strength2;
  wire w;
  assign (abc, strong0) w = 1;      // Error
  assign (strong0, pull1) w = 0;    // OK
  function int f(int, int b); return b; endfunction   // OK
endmodule
