module pattern7;
  typedef struct packed { logic [3:0] a; int b; } s_t;
  s_t s;
  int a[3];
  initial begin
    s = '{int: 1, default: 0};         // OK
    s = '{zz: 1, default: 0};          // Error
    a = '{zz: 1, default: 0};          // Error
  end
endmodule

module pattern7b;
  typedef struct packed { logic [3:0] a; int b; } s_t;
  typedef int row_t[2];
  s_t s;
  int a[3], b[3][2];
  localparam int N = 1;
  initial begin
    s = '{int: a, default: 0};         // Error
    a = '{int: 1, N: 2};               // OK
    b = '{row_t: 5, default: 0};       // Error
    b = '{row_t: '{1, 2}};             // OK
    s = '{type(a[0]): 1, default: 0};  // OK
  end
endmodule
