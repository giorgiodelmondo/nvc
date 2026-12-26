package p1;
  int count = 0;
  localparam int K = 1;
  typedef logic [3:0] t;
  function int next();
    return inner();
  endfunction
  function int inner();
    count = count + 1;
    return count;
  endfunction
  function int good(int x);
    return other(x) + K;
  endfunction
  function int other(int x);
    return x;
  endfunction
  task bump();
    count = count + 1;
  endtask
  task show();
    $display("%d", K);
  endtask
endpackage

module m1;
  import p1::*;
  int a, b;
  localparam int c = next();  // Error
  int d = p1::t;              // Error
  assign a = p1::count;       // Error
  initial begin
    b = next();               // Error
    b = good(1);              // OK
    bump();                   // Error
    show();                   // OK
    count = 5;                // Error
    p1::K = 4;                // Error
    b = p1::K;                // OK
  end
endmodule
