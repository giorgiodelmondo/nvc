import "DPI-C" context dpi4_scope = function string unit_scope();

package dpi4_pack;
  import "DPI-C" context dpi4_scope = function string pack_scope();
  import "DPI-C" function int dpi1_add(int a, int b);
  import "DPI-C" context task dpi1_task(int a, output int b);
  int start = dpi1_add(20, 30);
  function int add3(int a, b, c);
    return dpi1_add(dpi1_add(a, b), c);
  endfunction
endpackage

interface dpi4_if;
  import "DPI-C" function int dpi1_add(int a, int b);
  logic [7:0] d;
  function int calc();
    return dpi1_add(d, 1);
  endfunction
endinterface

module dpi4_sub #(parameter N = 0);
  import "DPI-C" context function string dpi4_scope();
  import "DPI-C" context function void dpi4_put(int value);
  import "DPI-C" context function int dpi4_get();
  initial begin
    dpi4_put(N * 11);
    #(N + 1) $display("%0d %s %0d", N, dpi4_scope(), dpi4_get());
  end
endmodule

module dpi4;
  import dpi4_pack::*;
  import "DPI-C" context function string dpi4_scope();
  import "DPI-C" context function int dpi4_line();
  import "DPI-C" context function int dpi4_get();
  import "DPI-C" context function int dpi4_get_from(string name);
  import "DPI-C" context function int dpi4_print(string s);
  import "DPI-C" function int dpi4_next();

  class counter;
    int value = dpi1_add(5, 1);
    chandle ptr;
  endclass

  genvar g;
  for (g = 1; g < 3; g++) begin : gen
    dpi4_sub #(g) u();
  end

  dpi4_if i0();
  counter obj;
  int a = 1, b, first = dpi4_next(), r1, r2, r3;
  wire [31:0] w = dpi1_add(a, 1);
  int comb;
  logic clk = 0;
  int count = 0;

  always_comb comb = add3(a, b, 100);
  always_ff @(posedge clk) count <= dpi1_add(count, 1);

  task automatic later(int d, output int r);
    #(d) dpi1_task(d, r);
  endtask

  initial begin
    #0 $display("%0d %0d", start, first);
    $display("%s %s %s", dpi4_scope(), pack_scope(), unit_scope());
    $display("%0d", dpi4_line());
    $display("%0d %0d %0d", dpi4_get(), dpi4_get_from("dpi4.gen[2].u"), dpi4_get_from("nothing"));
    $display("%0d", dpi4_print("a message"));
    #5 a = 7;
    b = 2;
    #1 $display("%0d %0d", w, comb);
    fork
      later(2, r1);
      later(3, r2);
      begin
        #1 r3 = dpi1_add(r1, 1);
      end
    join
    $display("%0d %0d %0d", r1, r2, r3);
    i0.d = 9;
    $display("%0d", i0.calc());
    obj = new;
    $display("%0d", obj.value);
    for (int i = dpi1_add(0, 0); i < dpi1_add(1, 2); i = dpi1_add(i, 1))
      #1 clk = !clk;
    #1 $display("%0d", count);
    $strobe("%0d", dpi1_add(a, 1));
    a = 10;
    #1 $display("%0d", dpi4_next());
  end

  final $display("%0d", dpi1_add(5, 5));
endmodule
