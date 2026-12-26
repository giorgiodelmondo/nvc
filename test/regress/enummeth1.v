package enummeth1_pack;
  typedef enum logic [2:0] { IDLE = 3'd1, RUN = 3'd4, WAIT_ACK = 3'd6 } state_t;
endpackage

module enummeth1;
  import enummeth1_pack::*;
  typedef enum { A, B, C, D } abcd_t;
  typedef enum bit signed [7:0] { NEG = -5, POS = 5 } sgn_t;
  typedef struct packed { state_t s; logic [3:0] v; } pair_t;

  state_t e;
  abcd_t  f;
  sgn_t   g;
  pair_t  p;
  state_t arr [2];
  state_t n;
  integer count = 0, errors = 0;

  localparam int NUM = f.num();
  logic [NUM-1:0] vec;

  always_comb n = e.next();
  always @(e.next) count = count + 1;

  function automatic state_t skip(state_t s, int unsigned k);
    for (int i = 0; i < k; i++)
      s = s.next();
    return s;
  endfunction

  initial begin
    e = IDLE;
    #1;
    if (n !== RUN) errors++;
    $display("%s %s %s", e.name(), e.name, n.name());
    for (int i = 0; i < 4; i++) begin
      $display("[%s] %0d next=%s prev=%s next2=%s prev5=%s", e.name(), e,
               n.name(), arr[0].name(), "x", "y");
      e = e.next();
      #1;
    end
    if (e !== RUN) errors++;
    if (e.next(2) !== IDLE) errors++;
    if (e.next(0) !== RUN) errors++;
    if (e.prev(4) !== IDLE) errors++;
    if (e.prev() !== IDLE) errors++;
    if (e.first() !== IDLE || e.last() !== WAIT_ACK) errors++;
    if (e.first !== IDLE || e.last !== WAIT_ACK) errors++;
    if (e.num() !== 3 || f.num !== 4 || $bits(vec) !== 4) errors++;
    if (skip(IDLE, 5) !== WAIT_ACK) errors++;
    f = D;
    if (f.next() !== A || f.prev(3) !== A) errors++;
    f = A;
    if (f.prev() !== D) errors++;
    g = POS;
    if (g.next() !== NEG || g.next() >= 0) errors++;
    g = g.next();
    if (g.name() != "NEG") errors++;
    p.s = WAIT_ACK;
    $display("%s %s", p.s.name(), p.s.next.name);
    arr[0] = RUN; arr[1] = IDLE;
    for (int i = 0; i < 2; i++)
      $display("%0d %s", i, arr[i].name());
    e = state_t'(3'd7);
    $display("<%s>", e.name());
    case (f.next())
      B: $display("case ok");
      default: errors++;
    endcase
    $write("%0s|%s|\n", f.name(), f.name());
    $display("%s", $sformatf("st=%s", p.s.name()));
    $display(f.name());
    if (count < 3) errors++;
    if (errors == 0) $display("PASSED");
    else $display("FAILED %0d", errors);
  end
endmodule

