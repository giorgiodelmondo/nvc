// Subroutines of the compilation unit scope declared after their use hide
// those in an enclosing instance
package upcall2_pkg;
  function int imported(int n);
    return n * 3;
  endfunction
endpackage

module upcall2_sub #(parameter int N = 4) ();
  int total;

  for (genvar i = 0; i < 2; i++) begin : g
    initial #(i + 1) bump(i + 1);
  end

  initial begin
    #10;
    if (value(N) != N + 2) $fatal(1, "got %0d", value(N));
    if ($bits(value(1)) != 10) $fatal(1, "got %0d", $bits(value(1)));
    if (with_default() != 8) $fatal(1, "got %0d", with_default());
    if (imported(5) != 15) $fatal(1, "got %0d", imported(5));
    if (only_above() != 77) $fatal(1, "got %0d", only_above());
    if (total != 3) $fatal(1, "got %0d", total);
  end

  always #1 total = get_total();
endmodule

int unit_total;

function [9:0] value(int n);
  return n + 2;
endfunction

function int with_default(int n = 7);
  return value(n) - 1;
endfunction

function int get_total;
  return unit_total;
endfunction

task bump(input int n);
  unit_total += n;
endtask

import upcall2_pkg::imported;

module upcall2;
  upcall2_sub #(.N(4)) u1 ();

  function int value(int n);
    return -1;
  endfunction

  function int only_above;
    return 77;
  endfunction

  task bump(input int n);
    $fatal(1, "wrong task");
  endtask

  initial #20 $display("PASSED");
  initial #21 $finish;
endmodule
