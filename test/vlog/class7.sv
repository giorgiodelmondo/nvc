module class7;
  class a_t;
    int c;
    event e;
    function new(int x); endfunction
    function void f(); endfunction
  endclass
  class b_t extends a_t;
    function new(); super.new(1); endfunction
  endclass
  class c_t extends a_t;                                   // Error
    int k;
  endclass
  typedef struct { int x; } st_t;
  a_t a; b_t b; st_t st; int i; string s; event e;
  initial begin
    a = new;                                               // Error
    a = new(1, 2);                                         // Error
    a = b;                                                 // OK
    b = a;                                                 // Error
    i = a;                                                 // Error
    a = a + 1;                                             // Error
    a.f(1);                                                // Error
    i = a.f();                                             // Error
    if (a == i) i = 1;                                     // Error
    if (a == b) i = 1;                                     // OK
    if (a > b) i = 1;                                      // Error
    st = a;                                                // Error
    a = st;                                                // Error
    s = a;                                                 // Error
    a[1] = 0;                                              // Error
    i = a.e;                                               // Error
    ->> a.e;                                               // Error
    -> a.c;                                                // Error
    @(a.e);                                                // OK
    if (a.e.triggered) i = 1;                              // OK
  end
endmodule
