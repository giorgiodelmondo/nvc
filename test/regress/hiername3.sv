// Names in a subroutine called from another instance are relative to the
// instance which declares it
module inner #(parameter int B = 0);
  int k = B;
  function int get(int x); return k + x; endfunction
endmodule

module chan #(parameter int B = 0);
  for (genvar g = 0; g < 4; g++) begin : gg
    reg [7:0] v = B + g;
    inner #(B * 2 + g) u();
  end

  task t(input int e);
    if (gg[3].v !== e) $fatal(1, "%0d %0d", gg[3].v, e);
    #1;
    if (gg[2].v !== e - 1) $fatal(1, "%0d %0d", gg[2].v, e);
    fork
      gg[0].v = e;
      #1 gg[1].v = e + 1;
    join
    if (gg[0].v !== e || gg[1].v !== e + 1) $fatal(1, "fork");
  endtask

  function int f();
    return gg[1].u.get(gg[3].v);
  endfunction
endmodule

module hiername3;
  chan #(100) v();
  chan #(50) w();

  // The same names in the module of the caller
  for (genvar g = 0; g < 4; g++) begin : gg
    reg [7:0] v = 10 + g;
    inner #(7) u();
  end

  initial begin
    #1;
    for (int i = 0; i < 3; i++) begin
      v.t(103);
      w.t(53);
      if (v.f() != 304 || w.f() != 154) $fatal(1, "%0d %0d", v.f(), w.f());
    end
    fork
      v.t(103);
      w.t(53);
    join
    if (gg[0].v !== 10 || gg[1].v !== 11 || gg[1].u.get(gg[3].v) != 20)
      $fatal(1, "caller");
    $display("PASSED");
  end
endmodule
