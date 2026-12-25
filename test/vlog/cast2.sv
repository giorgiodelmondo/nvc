class c; endclass

module cast2;
  typedef struct { int a; } u_t;
  typedef struct packed { logic a; } p_t;
  u_t u;
  p_t p;
  c   o;
  int i;
  initial begin
    p = p_t'(i);     // OK
    i = int'(p);     // OK
    i = int'(u);     // Error
    u = u_t'(i);     // Error
    i = int'(o);     // Error
    i = 8'(u);       // Error
  end
endmodule
