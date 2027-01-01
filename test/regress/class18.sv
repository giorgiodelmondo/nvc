// The randomize method of classes without random members
module class18;
  class base;
    int n;

    function new;
      n = randomize();
    endfunction

    function int go;
      return this.randomize() + later();
    endfunction

    function int later;
      return 10;
    endfunction
  endclass

  class derived extends base;
    int m = 4;

    virtual function int both;
      if (!randomize()) return 0;
      return super.randomize();
    endfunction
  endclass

  base    b;
  derived d;
  int     ok;

  initial begin
    b = new;
    d = new;
    if (b.n != 1) $fatal(1, "got %0d", b.n);
    if (b.go() != 11) $fatal(1, "got %0d", b.go());
    ok = d.randomize();
    if (ok != 1) $fatal(1, "got %0d", ok);
    if (d.both() != 1) $fatal(1, "got %0d", d.both());
    if (!d.randomize) $fatal(1, "without parentheses");
    void'(d.randomize());
    d.randomize();
    if (d.m != 4) $fatal(1, "got %0d", d.m);

    $display("PASSED");
  end
endmodule
