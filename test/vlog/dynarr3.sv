module top;
  int d[], e[], y;
  int m[][];                            // Error
  int k[4][];                           // Error
  int a[2];
  real r[];
  function int f(int x);
    return x;
  endfunction
  initial begin
    m[0] = new[3];                      // Error
    d = 5;                              // Error
    d = a;                              // Error
    y = d;                              // Error
    y = d + e;                          // Error
    y = f(d);                           // Error
    y = d == a;                         // Error
    d = '{1, 2};                        // Error
    d = y ? e : 1;                      // Error
  end
endmodule
