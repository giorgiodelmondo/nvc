module systf1;
  typedef enum { A, B } e_t;
  e_t   e;
  int   x, d[];
  const int k = 1;
  initial begin
    $nosuch(1);                          // Warning
    x = $nosuch2;                        // Warning
    $display("%s", $typename(e));        // OK
    if ($cast(e, 1)) x = 1;              // OK
    $cast(e);                            // Error
    $cast(k, 1);                         // Error
    x = $cast(e + 1, 1);                 // Error
  end
endmodule
