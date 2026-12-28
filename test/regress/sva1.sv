// Syntax of concurrent assertions: most are disabled
package sva1_pack;
  sequence s_pack(a, b);
    a ##1 b;
  endsequence : s_pack

  property p_pack(logic x, y);
    x |-> ##[1:3] y;
  endproperty

  let maxi(a, b) = a > b ? a : b;
  localparam WAIT = 4;
endpackage

property p_unit(clk, a);
  @(posedge clk) a;
endproperty

interface sva1_if(input logic clk);
  logic req, ack;
  default clocking cb @(posedge clk);
    default input #1step output #2;
    input req, ack;
    property p_cb; req |=> ack; endproperty
  endclocking : cb
  a_if: assert property (req |-> ##[0:$] ack);
  modport m (input req, output ack);
endinterface

module sub #(parameter N = 2) (input logic clk, rst_n, input logic [N-1:0] d);
  import sva1_pack::*;
  typedef enum logic [1:0] { IDLE, RUN } state_t;
  typedef logic [N-1:0] vec_t;
  state_t st;
  logic a, b, c, en, clk2;
  logic [7:0] data;
  logic [3:0] mem [0:3];

  default clocking @(posedge clk); endclocking
  default disable iff (!rst_n);

  // Declarations used before and after
  assert property (later);
  property later;
    a ##1 b |-> c;
  endproperty : later

  sequence s1;
    @(posedge clk) a ##1 b ##[1:2] c;
  endsequence

  sequence s2(local input logic [7:0] v, untyped u, sequence s = s1, event e,
              logic w[2:0] = '{0, 1, 0}, c = 1'b1);
    logic [7:0] x, y = 8'h1;
    vec_t z;
    sva1_pack::vec2_t zz;
    vec_t [1:0] zzz;
    var int k;
    int unsigned i;
    (a, x = v, y++, z += 1, $display("%d", x)) ##1 (u == x)[*2] ##0 s;
  endsequence

  property p1(int n = 1, property q, sequence s);
    int t;
    @(posedge clk iff en or negedge clk2)
    disable iff (!rst_n || c)
    (a, t = data) |=> ##n (data == t + 1) and q or not s;
  endproperty

  property p2;
    if (a) b |-> c else if (c) a
  endproperty

  property p3;
    case (st)
      IDLE, RUN: a |-> b;
      2'b10: b;
      default: c;
    endcase
  endproperty

  // Repetition
  a1: assert property (@(posedge clk) a[*2] ##1 b[*1:3] ##1 c[*] ##1 a[+]
                       ##1 b[=2] ##1 c[->1:2] ##1 (a ##1 b)[*0:$]);
  assert property (@(posedge clk) a ##[*] b ##[+] c ##[2:$] a ##N b ##(N+1) c
                   ##sva1_pack::WAIT a);
  // Operators
  a2: assert property (a ##1 b and c intersect a or b) else $error("fail");
  assert property (a throughout (b ##1 c) within (a [*4]));
  assert property (first_match(a ##[1:4] b, data = 1, $display("x")) |-> c);
  assert property (a |-> b #-# c) else begin : fail
    int i; $error("%0d", $past(data)); for (i = 0; i < 3; i++) $display(i);
    if (a) $display("x"); else if (b) $display("y"); else ;
    case (st) IDLE, RUN: ; 2'h2: begin end default $display; endcase
    fork #1 $display; @(posedge clk); join_none
    do i++; while (i < 5);
    assert (a) else $error("inner");
    wait (a) ;
    repeat (2) @(posedge clk) ;
  end : fail
  assert property (a #=# always b);
  assert property (always [2:5] a);
  assert property (s_always [2:5] a until b);
  assert property (nexttime a s_until b);
  assert property (s_nexttime [2] a until_with b);
  assert property (eventually [2:5] a s_until_with b);
  assert property (s_eventually a);
  assert property (s_eventually [2:$] a implies b iff c);
  assert property (strong(a ##1 b) or weak(b ##1 c));
  assert property (accept_on (a) reject_on (b) c);
  assert property (sync_accept_on (a) sync_reject_on (b) c |-> a);
  assert property (not (a and b) or !(a && b) or ~a or &d or ~|d or ^d);
  // Expressions
  assert property (@(posedge clk) disable iff (rst_n == 1'b0)
      {a, b} == 2'b01 && {2{a}} != '0 || data[3:0] inside {[1:3], 5, 4'b1x0?}
      |-> data[a +: 2] == 2'(d) ? vec_t'(3) === signed'(d) : mem[1][2:0] > 4);
  assert property (data dist { 1 := 2, [2:5] :/ 3, 7 });
  assert property ($rose(a) |-> $past(data, 2, en, @(posedge clk)) == data
      ##1 $stable(b) ##1 $fell(c, @(negedge clk)) ##1 $changed(data)
      ##1 $sampled(a) ##1 $past_gclk(a) ##1 $onehot0(data) ##1 $past(a,,en)
      ##1 $countones({a, b}) == 1 ##1 $bits(logic [3:0]) == 4
      ##1 mem.and() with (item[0]) ##1 !$isunknown(data));
  assert property (@(posedge clk) s1.triggered |-> s2(1, a, s1, posedge clk).matched);
  assert property (s_pack(a, b) |-> p_pack(.x(a), .y(b)));
  assert property (sva1_pack::s_pack(a, , ) |-> maxi(a, b) == b);
  assert property (@(posedge clk) a ##1 @(posedge clk2) b |=> @(negedge clk) c);
  assert property (@clk a);
  assert property (@$global_clock a);
  assert property (p1(.n(2), .q(a |-> b), .s(s1)));
  assert property (p2);
  assert property (p_unit(clk, a));
  assert property (@(posedge clk) undeclared_name |-> other.name.here);
  // Other kinds
  assume property (a |-> b);
  m1: assume property (p3) $display("pass"); else $display("fail");
  c1: cover property (@(posedge clk) a ##1 b) $display("covered");
  cover sequence (@(posedge clk) disable iff (c) a ##1 b);
  cover property (a) begin end
  restrict property (a);
  r1: restrict property (@(posedge clk) a |-> b);
  assert property (@(posedge clk)
                   a) ;
  let both(x, y = 1) = x && y;
  let zero = 0;

  for (genvar i = 0; i < N; i++) begin : g
    logic x;
    ag: assert property (d[i] |-> ##1 d[i]);
    assign x = d[i];
    if (i == 5) begin
      assert property (never_built);
    end
  end

  always @(posedge clk) begin
    if (a) lp: assert property (b ##1 c) else $error("p");
    cover property (a);
    assume property (a);
    restrict property (a);
    a <= b;
  end

  initial assert property (a);

  always_comb begin
    assert property (a);
    c = b;
    assert (c === b);
    assert #0 (c === b) else $error("deferred");
    assert #0 (b !== 1'b1) else $display("deferred assertion");
    assert final (c === b);
  end
  assert #0 (N == 2 || N == 3);
endmodule

module checks (input logic x, clk);
  a_bound: assert property (@(posedge clk) x !== 0);
endmodule

bind sub checks u_checks (.x(a), .clk(clk));

program prog(input logic clk, input int count);
  cover property (@(posedge clk) 1);
  initial begin
    $assertoff(0, sva1.u1.a1);
    $asserton;
    #1;
    expect (@(posedge clk) 1 ##1 1) else $display("FAILED -- expect");
    repeat (5) @(posedge clk);
    #1 if (count == 5 && sva1.u1.c === 1 && sva1.u2.g[2].x === 1)
      $display("PASSED");
    else
      $display("FAILED %0d", count);
  end
endprogram

module sva1;
  logic clk = 0, rst_n = 0;
  int count = 0;
  sva1_if i(clk);
  sub u1 (clk, rst_n, 2'b11);
  sub #(3) u2 (clk, rst_n, 3'b111);
  prog p(clk, count);
  always #5 clk = ~clk;
  initial u1.b = 1;
  always @(posedge clk) begin
    count++;
    // The property is false but nothing is reported
    nope: assert property (count > 100) else $display("FAILED -- nope");
  end
endmodule
