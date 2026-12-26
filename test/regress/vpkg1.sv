// Declarations in packages, see 1800-2023 section 26
package base_pkg;
  parameter int WIDTH = 12;
  localparam DEPTH = 2 ** 4;
  localparam logic [79:0] WIDE = 80'hfeed_0123_4567_89ab_cdef;
  localparam real RATIO = 1.5;
  typedef logic [WIDTH-1:0] word_t;
  typedef enum logic [1:0] { IDLE, BUSY = 2'd2, DONE } state_t;
  typedef struct packed {
    state_t st;
    word_t  data;
  } item_t;

  function automatic word_t twice(input word_t x);
    return helper(x) + helper(x);
  endfunction

  function automatic word_t helper(input word_t x);   // Used before here
    return x;
  endfunction

  function automatic int fact(int n);
    if (n <= 1) return 1;
    else return n * fact(n - 1);
  endfunction

  function void split(input word_t w, output logic [5:0] hi, lo);
    {hi, lo} = w;
  endfunction

  localparam int FACT5 = fact(5);

  task automatic wait_add(input int a, b, output int sum);
    #1 sum = a + b;
    nested();
  endtask

  task nested();
    #2 $display("nested %0t", $time);
  endtask
endpackage : base_pkg

package top_pkg;
  import base_pkg::*;
  export base_pkg::word_t, base_pkg::IDLE;
  typedef word_t [1:0] pair_t;
  localparam TOTAL = WIDTH + DEPTH;
endpackage

package all_pkg;
  import base_pkg::twice;
  import base_pkg::state_t;
  export *::*;
  typedef enum { RED, GREEN } colour_t;
endpackage

package star_pkg;
  import all_pkg::*;
  export all_pkg::*;
endpackage

// Imports in the header are visible in the parameter and port lists
module sub1 import base_pkg::*; #(parameter W = WIDTH)
  (input logic [W-1:0] a, output word_t q, input state_t s);
  assign q = s == BUSY ? twice(a) : '1;
endmodule

module sub2 (input base_pkg::word_t a, output base_pkg::item_t q);
  assign q.st = base_pkg::DONE;
  assign q.data = a ^ base_pkg::WIDTH'(base_pkg::WIDE);
endmodule

module sub3 #(parameter int DEPTH = 0)
  (input logic [7:0] WIDTH, output logic [31:0] o);
  assign o = WIDTH + DEPTH;
endmodule

module vpkg1;
  import top_pkg::*;

  int     errors = 0;
  word_t  a, q1;                        // Exported by top_pkg
  pair_t  p;
  base_pkg::state_t s;
  base_pkg::item_t  q2;
  logic [5:0] hi, lo;
  int         sum;

  sub1 #(.W(top_pkg::TOTAL - 16)) u1 (.a(a), .q(q1), .s(s));
  sub2 u2 (.a, .q(q2));

  if (base_pkg::DEPTH == 16) begin : g
    import base_pkg::DEPTH;
    localparam int L = base_pkg::fact(4) + DEPTH;
    wire [7:0] WIDTH = 8'd3;
    wire [31:0] o;
    sub3 #(.DEPTH(5)) u3 (.*);
  end

  task check(input int line, input logic [79:0] got, want);
    if (got !== want) begin
      $display("line %0d: got %h expected %h", line, got, want);
      errors = errors + 1;
    end
  endtask

  // A local declaration hides the wildcard import
  function automatic int twice(int x);
    return x + 100;
  endfunction

  initial begin
    import base_pkg::RATIO;
    a = 12'h123;
    s = base_pkg::BUSY;
    p = {12'h111, 12'h222};
    #1;
    check(`__LINE__, q1, 12'h246);
    check(`__LINE__, q2, {2'd3, 12'h123 ^ 12'hdef});
    check(`__LINE__, p[1], 12'h111);
    check(`__LINE__, TOTAL, 28);
    check(`__LINE__, IDLE, 0);
    check(`__LINE__, twice(1), 101);
    check(`__LINE__, base_pkg::twice(12'hfff), 12'hffe);
    check(`__LINE__, all_pkg::twice(12'h001), 12'h002);
    check(`__LINE__, star_pkg::GREEN, 1);
    check(`__LINE__, all_pkg::state_t'(2) == s, 1);
    check(`__LINE__, base_pkg::WIDE[79:64], 16'hfeed);
    check(`__LINE__, base_pkg::FACT5, 120);
    check(`__LINE__, base_pkg::fact(6), 720);
    check(`__LINE__, g.L, 40);
    check(`__LINE__, g.o, 8);
    check(`__LINE__, $bits(base_pkg::item_t), 14);
    check(`__LINE__, base_pkg::state_t'(2'd2) == base_pkg::BUSY, 1);
    check(`__LINE__, base_pkg::item_t'{st: base_pkg::DONE, data: 1}, 14'h3001);
    if (RATIO != 1.5) errors = errors + 1;
    base_pkg::split(12'habc, hi, lo);
    check(`__LINE__, {hi, lo}, 12'habc);
    base_pkg::wait_add(4, 5, sum);
    check(`__LINE__, sum, 9);
    check(`__LINE__, $time, 4);
    if (errors == 0) $display("PASSED"); else $display("FAILED %0d", errors);
  end
endmodule
