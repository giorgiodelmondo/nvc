module class8;
  class a_t;
    local int a;
    protected int b;
    static int s;
    function void f(); endfunction
    local function void priv(); endfunction
  endclass
  class b_t extends a_t; endclass
  virtual class v_t; endclass
  a_t a; b_t b; v_t v; int i;
  initial begin
    a.a = 1;                                               // Error
    a.b = 2;                                               // Error
    a.nope = 3;                                            // Error
    a.nofn(1);                                             // Error
    a.priv();                                              // Error
    b = new;                                               // OK
    v = new;                                               // Error
    i = this.i;                                            // Error
    a_t::f();                                              // Error
    a_t::s = 1;                                            // OK
    i = a.randomize();                                     // Error
  end
endmodule
