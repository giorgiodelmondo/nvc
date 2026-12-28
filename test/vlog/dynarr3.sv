module top;
  int d[], e[], y;
  int m[][];                            // OK
  int k[4][];                           // OK
  int a[2];
  real r[];
  function int f(int x);
    return x;
  endfunction
  initial begin
    m[0] = new[3];                      // OK
    d = 5;                              // Error
    d = a;                              // OK
    y = d;                              // Error
    y = d + e;                          // Error
    y = f(d);                           // Error
    y = d == a;                         // OK
    d = '{1, 2};                        // OK
    d = y ? e : 1;                      // Error
  end
endmodule
