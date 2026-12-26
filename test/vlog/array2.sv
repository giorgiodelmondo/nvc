module array2;
  int a [4], b [4], c [2][4];
  int d [2] = '{1, 2};       // Error
  logic x;
  int i;
  typedef union packed { logic [1:0] a; logic [1:0] b; } u_t;
  u_t u;
  function int f(int x);
    return x;
  endfunction
  assign x = a == b;         // Error
  initial begin
    a = b;                   // Error
    a <= b;                  // Error
    c[1] = b;                // Error
    a[0:1] = b[2:3];         // Error
    a = '{default: 0};       // Error
    a = {1, 2, 3, 4};        // Error
    i = f(a);                // Error
    if (a == b) i = 1;       // Error
    i = c[1][2];             // OK
    i = a[2][5:3];           // OK
    u = '{1, 2};             // Error
    force a = '{default: 0}; // OK
    force a = a;             // OK
    release a;               // OK
    force a = b;             // Error
    release a[0:1];          // Error
    release c[0];            // Error
  end
endmodule
