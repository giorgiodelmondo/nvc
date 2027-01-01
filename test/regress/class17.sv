// Null, conditional expressions and constant handles
module class17;
  class base;
    int v;

    function new(int x);
      v = x;
    endfunction

    static function int two();
      return 2;
    endfunction

    static function bit yes;
      return 1;
    endfunction

    function int get();
      return v;
    endfunction

    function int scale;
      if (get > 3)
        return get * two;
      scale = get;
    endfunction
  endclass

  class left extends base;
    function new(int x);
      super.new(x);
    endfunction
  endclass

  class right extends base;
    function new(int x);
      super.new(x);
    endfunction
  endclass

  function automatic void change(const ref base b);
    b.v = 20;
  endfunction

  base  b;
  left  l;
  right r;

  initial begin
    const automatic base c = new(5);

    // Comparison of two null handles
    if (!(null == null)) $fatal(1, "null == null");
    if (null != null) $fatal(1, "null != null");
    if (!(null === null)) $fatal(1, "null === null");
    if (null !== null) $fatal(1, "null !== null");

    // Operands with different classes
    l = new(3);
    r = new(4);
    for (int i = 0; i < 2; i++) begin
      b = i == 0 ? l : r;
      if (b.v != 3 + i) $fatal(1, "got %0d", b.v);
      b = i == 0 ? b : l;
      if (b.v != 3) $fatal(1, "got %0d", b.v);
      b = i == 0 ? null : r;
      if ((b == null) != (i == 0)) $fatal(1, "null for %0d", i);
      b = i == 0 ? null : null;
      if (b != null) $fatal(1, "not null");
    end

    // The object of a constant handle can be changed
    c.v = 9;
    if (c.v != 9) $fatal(1, "got %0d", c.v);
    b = c;
    change(b);
    if (c.v != 20) $fatal(1, "got %0d", c.v);

    // Functions without parentheses
    if (base::two != 2) $fatal(1, "got %0d", base::two);
    if (!base::yes) $fatal(1, "not yes");
    if (base::two + base::two() != 4) $fatal(1, "wrong sum");
    if (c.scale() != 40) $fatal(1, "got %0d", c.scale());
    c.v = 3;
    if (c.scale() != 3) $fatal(1, "got %0d", c.scale());

    $display("PASSED");
  end
endmodule
