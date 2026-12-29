module class6;
  class a_t;
    local int a;
    protected int b;
    static int s;
    function new(int x); endfunction
    function void f(); endfunction
    static function int bad(); return a; endfunction       // Error
    local function void priv(); endfunction
    virtual function int vf(int x); return 0; endfunction
  endclass
  class b_t extends a_t;
    function new(); super.new(1); endfunction
    function int g(); return a; endfunction                // Error
    function int h(); return b; endfunction                // OK
    function void i(); priv(); endfunction                 // Error
    virtual function int vf(int x, int y);                 // Error
      return 0;
    endfunction
  endclass
  class late_t extends a_t;
    int k;
    function new();
      k = 1;
      super.new(1);                                        // Error
    endfunction
  endclass
  virtual class v_t;
    pure virtual function int f();
  endclass
  class w_t extends v_t; endclass                          // Error
  class u_t extends missing_t; endclass                    // Error
  class w_t; endclass                                      // Error
  class d_t;
    int x;
    int x;                                                 // Error
    function void f(); endfunction
    function void f(); endfunction                         // Error
    extern function void nobody();                         // Error
  endclass
  function void d_t::other(); endfunction                  // Error
  typedef class never_t;                                   // Error
endmodule
