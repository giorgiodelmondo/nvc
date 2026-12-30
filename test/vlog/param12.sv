module param12;
  localparam a = f(5);              // Error
  localparam b = g(5);              // OK
  parameter  c = h(1);              // Error
  localparam d = 4;                 // OK
  function int f(int x); return x + a; endfunction
  function int g(int x); return x == 0 ? d : g(x - 1); endfunction
  function int h(int x); return i(x); endfunction
  function int i(int x); return x + c; endfunction
endmodule
