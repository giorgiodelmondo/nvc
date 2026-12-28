module top;
  typedef struct packed {
    int         a = 5;                  // Error
    logic [3:0] b;
  } s1;
  typedef struct {
    int         a = 5;                  // OK
    logic [3:0] b;
  } s2;
  s1 x;
  s2 y;
endmodule
