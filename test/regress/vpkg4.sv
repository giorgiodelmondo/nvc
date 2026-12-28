// Variables declared outside of any module, see IEEE 1800-2023 section 3.12.1
`timescale 1ns/1ns

int g = 3;
typedef struct packed { logic [3:0] a, b; } pair_t;
pair_t up = 8'h5a;
parameter int P = twice(4);

function automatic int twice(int a);
  return a * 2;
endfunction

function automatic int plus(int a);
  return a + g;
endfunction

task addg(int d);
  #1 g += d;
endtask

module m1;
  initial #5 $unit::g = 50;
endmodule

// A second group of declarations
int h = g + 1;
event ue;

module vpkg4;
  int g = 77;
  int got = 0;

  m1 u ();

  always @(ue) got = $unit::g;

  initial begin
    if ($unit::g !== 3 || g !== 77 || h !== 4 || P !== 8)
      $fatal(1, "%0d %0d %0d %0d", $unit::g, g, h, P);
    if ($unit::plus(1) !== 4 || up !== 8'h5a) $fatal(1, "initial");
    $unit::g = 4;
    if (plus(1) !== 5) $fatal(1, "function");
    addg(3);
    if ($unit::g !== 7 || $time !== 1) $fatal(1, "task");
    $unit::addg(1);
    if ($unit::g !== 8) $fatal(1, "scoped task");
    up.a = 4'hc;
    if ($unit::up !== 8'hca) $fatal(1, "structure");
    #8 -> ue;
    #1;
    if (got !== 50) $fatal(1, "event");
    $display("PASSED");
  end
endmodule
