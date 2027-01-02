// Types taken from an interface through a port or an instance
interface types_if #(parameter int W = 4, parameter type T = bit);
  typedef logic [W-1:0] word_t;
  typedef struct packed { word_t hi; T lo; } pair_t;
  typedef enum logic [1:0] { IDLE, RUN, DONE } state_t;
  typedef struct { int n; word_t w; string s; } rec_t;
  pair_t pair;
  state_t state;
  rec_t rec;
  modport m (input pair, output state);
endinterface

interface outer_if #(parameter int W = 4);
  types_if #(W, logic [2:0]) inner ();
  typedef inner.pair_t pair_t;
  typedef inner.word_t word_t;
  pair_t p;
endinterface

module sub #(parameter int EXP = 0, parameter type U = int) (types_if bus, input U x);
  typedef bus.pair_t pair_t;
  typedef bus.word_t word_t;
  typedef bus.state_t state_t;
  typedef bus.rec_t rec_t;
  localparam int N = $bits(pair_t);
  pair_t p;
  state_t st;
  rec_t r;
  word_t mem [4];
  logic [N-1:0] flat;
  function automatic word_t inv(word_t a);
    return ~a;
  endfunction
  function automatic int lo(pair_t a);
    return int'(a.lo);
  endfunction
  assign flat = p;
  always_comb p.hi = inv(bus.pair.hi);
  assign p.lo = bus.pair.lo;
  initial begin
    word_t local_w;
    st = bus.state;
    #1;
    if (N !== EXP) $fatal(1, "N %0d %0d", N, EXP);
    if ($bits(x) !== 32) $fatal(1, "x");
    local_w = '1;
    mem[2] = local_w;
    if (mem[2] !== {$bits(word_t){1'b1}}) $fatal(1, "mem");
    if (flat !== {~bus.pair.hi, bus.pair.lo}) $fatal(1, "flat %b", flat);
    if (lo(p) !== int'(bus.pair.lo)) $fatal(1, "lo");
    r = '{n: 5, w: 3, s: "abc"};
    bus.rec = r;
    st = state_t'(2);
    bus.state = st;
  end
endmodule

module many (outer_if a[2]);
  typedef a[1].inner.pair_t pair_t;
  typedef a[0].word_t word_t;
  pair_t x;
  word_t y;
  initial begin
    #1 x = a[1].p;
    if (x.lo !== 3'd5 || $bits(y) != 6) $fatal(1, "many %b", x);
  end
endmodule

module intf11;
  types_if #(8) b8 ();
  types_if #(16, logic [3:0]) b16 ();
  sub #(9) u8 (b8, 1);
  sub #(.EXP(20)) u16 (.bus(b16), .x(2));
  outer_if #(6) o[2] ();
  many um (o);

  localparam int K = 10;
  types_if #(.W(K)) b10 ();
  typedef b10.word_t ten_t;
  types_if #(.W($bits(ten_t) + 1), .T(ten_t)) b11 ();
  typedef b11.pair_t p21_t;
  ten_t t;
  p21_t q;

  initial begin
    b8.pair = 9'h155; b16.pair = 20'hab123;
    b8.state = b8.IDLE;
    o[1].p.lo = 5;
    o[1].p.hi = 1;
    t = '1;
    q.hi = '1; q.lo = t;
    b10.pair.hi = t;
    b11.pair = q;
    #2;
    if (t !== 10'h3ff || $bits(p21_t) != 21 || q !== '1) $fatal(1, "local");
    if (b8.rec.n != 5 || b8.rec.s != "abc" || b8.state !== 2) $fatal(1, "rec");
    if (b11.pair.lo !== 10'h3ff) $fatal(1, "b11");
    $display("PASSED");
  end
endmodule
