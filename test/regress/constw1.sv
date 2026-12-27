// Constants whose width depends on a parameter
package constw1_pkg;
  localparam int PW = 6;
  typedef logic [PW-1:0] p_t;
  localparam p_t PK = {3'h5, 3'h2};
endpackage

module constw1_sub #(parameter int N = 8, parameter int F = 5);
  import constw1_pkg::*;

  localparam int H = N / 2;
  localparam [N-1:0] PLAIN = 7;
  localparam [N-1:0] CAT   = {4'h3, 4'h4};
  localparam [N-1:0] REP   = {2{4'h5}};
  localparam [N-1:0] ORR   = 8'h01 | 8'h02;
  localparam [N-1:0] NEG   = -3;
  localparam [N-1:0] SUM   = 2 + 3;
  localparam [N-1:0] CND   = 1 ? 8'h11 : 8'h12;
  localparam [N-1:0] SHL   = 8'h11 << 2;
  localparam [N-1:0] INV   = ~PLAIN;
  localparam [N-1:0] SEL   = CAT[3:0];
  localparam [N-1:0] ONE   = CAT[2];
  localparam [N-1:0] TWICE = {CAT[H-1:0], CAT[H-1:0]};
  localparam logic signed [N-1:0] SGN = 9'h1f0;
  localparam NEXT = SGN >>> 1;
  localparam BITS = $bits(CAT);
  localparam ONES = $countones(INV);
  localparam FROMPK = PK + 1;

  typedef logic [N-1:0] word_t;
  localparam word_t WORD = {4'ha, 4'hb};
  localparam CAST = word_t'(12'habc) + 1;
  localparam int CASTI = int'(word_t'(12'habc));

  typedef struct packed { logic [N-1:0] hi; logic [3:0] lo; } s_t;
  localparam s_t ST = {8'h03, 4'h4};
  localparam s_t SP = '{hi: CAT, lo: 4'h9};
  localparam [N-1:0] FIELD = SP.hi;

  localparam logic [N-1:0] ARR [2] = '{CAT, {4'h1, 4'h2}};
  localparam [N-1:0] ELEM = ARR[1];

  function automatic word_t inc(input word_t x);
    return x + 1;
  endfunction
  localparam [N-1:0] CALL = inc(9'h1ff);
  localparam int CALLI = inc(9'h1ff) + 3;

  typedef enum bit [N-6:0] {IDLE, RUN, STOP} st_t;
  typedef enum bit [N-5:0] {E1 = 1, E2 = 2, E4 = 4, E5, E3 = E1 + E2} hot_t;
  typedef enum logic [N-1:0] {F0 = F, F1, F2 = CAT, F3} from_t;
  localparam st_t FIRST = RUN;
  localparam int LAST = STOP + 1;

  // The type depends on the variable of the loop
  for (genvar i = 2; i < 4; i++) begin : l
    typedef enum logic [i:0] {G0, G1, G2 = 2, G3} loop_t;
    loop_t x = G3;
  end

  logic [F1-1:0] vec;
  st_t s = RUN;
  int errors = 0, taken = 0;

  if (CAT == 8'h34) begin : g
    initial taken = 1;
  end
  if (RUN == 1 && E5 == 5) begin : h
    initial #1 taken++;
  end

  task check(input string name, input longint got, want);
    if (got !== want) begin
      $display("FAILED %m %s: %0d, expected %0d", name, got, want);
      errors++;
    end
  endtask

  initial begin
    #2;
    check("PLAIN", PLAIN, 7);
    check("CAT", CAT, 'h34);
    check("REP", REP, 'h55);
    check("ORR", ORR, 3);
    check("NEG", NEG, (1 << N) - 3);
    check("SUM", SUM, 5);
    check("CND", CND, 'h11);
    check("SHL", SHL, 'h44);
    check("INV", INV, (1 << N) - 8);
    check("SEL", SEL, 4);
    check("ONE", ONE, 1);
    check("TWICE", TWICE, N == 8 ? 'h44 : 'hd34);
    check("SGN", SGN, N == 8 ? -16 : 'h1f0);
    check("NEXT", NEXT, N == 8 ? -8 : 'hf8);
    check("BITS", BITS, N);
    check("ONES", ONES, N - 3);
    check("FROMPK", FROMPK, 'h2b);
    check("WORD", WORD, 'hab);
    check("CAST", CAST, N == 8 ? 'hbd : 'habd);
    check("CASTI", CASTI, N == 8 ? 'hbc : 'habc);
    check("ST", ST, 'h34);
    check("SP", SP, 'h349);
    check("FIELD", FIELD, 'h34);
    check("ARR0", ARR[0], 'h34);
    check("ELEM", ELEM, 'h12);
    check("CALL", CALL, N == 8 ? 0 : 'h200);
    check("CALLI", CALLI, N == 8 ? 3 : 'h203);
    check("IDLE", IDLE, 0);
    check("RUN", RUN, 1);
    check("STOP", STOP, 2);
    check("E1", E1, 1);
    check("E2", E2, 2);
    check("E4", E4, 4);
    check("E5", E5, 5);
    check("E3", E3, 3);
    check("F0", F0, F);
    check("F1", F1, F + 1);
    check("F2", F2, 'h34);
    check("F3", F3, 'h35);
    check("FIRST", FIRST, 1);
    check("LAST", LAST, 3);
    check("vec", $bits(vec), F + 1);
    check("taken", taken, 2);
    check("l2", $bits(l[2].x), 3);
    check("l3", $bits(l[3].x), 4);
    check("x2", l[2].x, 3);
    check("x3", l[3].x, 3);
    if (s.name() != "RUN" || s.next() != STOP) begin
      $display("FAILED %m name %s", s.name());
      errors++;
    end
  end
endmodule

module constw1;
  constw1_sub u8 ();
  constw1_sub #(.N(12), .F(9)) u12 ();

  initial #3 if (u8.errors == 0 && u12.errors == 0) $display("PASSED");
endmodule
