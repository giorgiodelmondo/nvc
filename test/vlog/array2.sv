module array2;
  int a [4], b [4], c [2][4];
  int d [2] = '{1, 2};       // OK
  logic x;
  int i;
  typedef union packed { logic [1:0] a; logic [1:0] b; } u_t;
  u_t u;
  function int f(int x);
    return x;
  endfunction
  assign x = a == b;         // OK
  initial begin
    a = b;                   // OK
    a <= b;                  // OK
    c[1] = b;                // OK
    a[0:1] = b[2:3];         // OK
    a = '{default: 0};       // OK
    a = {1, 2, 3, 4};        // Error
    i = f(a);                // Error
    if (a == b) i = 1;       // OK
    i = c[1][2];             // OK
    i = a[2][5:3];           // OK
    u = '{1, 2};             // Error
    force a = '{default: 0}; // OK
    force a = a;             // OK
    release a;               // OK
    force a = b;             // OK
    release a[0:1];          // OK
    release c[0];            // OK
  end
endmodule
