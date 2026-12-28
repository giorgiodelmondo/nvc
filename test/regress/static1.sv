// Variables of static tasks and functions keep their value between calls:
// see 1800-2023 section 13.3.1
module static1;
  int fails = 0;

  task check(input int line, got, expect_);
    if (got !== expect_) begin
      $display("line %0d: got %0d, expected %0d", line, got, expect_);
      fails = fails + 1;
    end
  endtask

  // Read before it is assigned
  task count(input int k, output int r);
    int n;
    n = n + k;
    r = n;
  endtask

  // Only some bits of an output or a result are assigned
  task set_bit(input int nth, output [3:0] r);
    r[nth] = 1;
  endtask

  function [3:0] latch(input en, input [3:0] v);
    if (en) latch = v;
  endfunction

  // Nested block and array
  task store(input int nth, input [7:0] v, output [7:0] first);
    begin : blk
      reg [7:0] mem[0:3];
      mem[nth] = v;
      first = mem[0];
    end
  endtask

  // Each call has a copy of the variables
  task automatic count_auto(input int k, output int r);
    int n;
    n = n + k;
    r = n;
  endtask

  function automatic int sum_auto(input int k);
    if (k == 0) return 0;
    return sum_auto(k - 1) + k;
  endfunction

  // One copy of the arguments when two calls overlap
  int log[2], nlog = 0;
  task late(input int k);
    #1;
    log[nlog] = k;
    nlog = nlog + 1;
  endtask

  // Always assigned first
  function [7:0] popcount(input [7:0] v);
    integer i;
    popcount = 0;
    for (i = 0; i < 8; i = i + 1)
      popcount = popcount + v[i];
  endfunction

  // Constant function
  function int pick(input int k);
    int n;
    if (k > 2) n = k;
    return n;
  endfunction
  localparam P = pick(7);

  // Hierarchical names
  task add(input int a, b);
    int sum;
    sum = a + b;
  endtask

  int changes = 0;
  always @(add.sum) changes = changes + 1;

  int r;
  logic [3:0] v;
  logic [7:0] b;

  initial begin
    count(1, r); check(`__LINE__, r, 1);
    count(2, r); check(`__LINE__, r, 3);
    count(3, r); check(`__LINE__, r, 6);
    set_bit(1, v); check(`__LINE__, v === 4'bxx1x, 1);
    set_bit(3, v); check(`__LINE__, v === 4'b1x1x, 1);
    v = latch(1, 9); check(`__LINE__, v, 9);
    v = latch(0, 3); check(`__LINE__, v, 9);
    store(0, 8'h55, b); check(`__LINE__, b, 8'h55);
    store(2, 8'haa, b); check(`__LINE__, b, 8'h55);
    count_auto(1, r); check(`__LINE__, r, 1);
    count_auto(2, r); check(`__LINE__, r, 2);
    check(`__LINE__, sum_auto(4), 10);
    check(`__LINE__, popcount(8'hb1), 4);
    check(`__LINE__, P, 7);

    fork
      late(2);
      late(5);
    join
    check(`__LINE__, log[0], 5);
    check(`__LINE__, log[1], 5);

    add(1, 2); check(`__LINE__, add.sum, 3);
    #1 add(4, 4);
    #1 add.sum = 77;
    #1 check(`__LINE__, add.sum, 77);
    check(`__LINE__, changes, 3);

    if (fails == 0) $display("PASSED");
  end
endmodule
