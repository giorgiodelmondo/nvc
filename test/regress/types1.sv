module types1_sub #(parameter int N = 4) (
    input logic clk, input logic [7:0] d [N], output logic [7:0] sum);
  typedef logic [7:0] table_t [N];
  table_t t;
  always_comb begin
    sum = 0;
    foreach (d[i]) begin
      t[i] = d[i] + 1;
      sum += t[i];
    end
  end
endmodule

module types1;
  localparam N = 3;
  typedef logic [3:0] nib_t;
  typedef nib_t [1:0] pair_t;
  typedef logic signed [7:0] s8_t;
  typedef logic [7:0] mem_t [0:3];
  typedef mem_t grid_t [2];
  typedef enum logic [1:0] { IDLE, RUN = 2, DONE } state_t;
  typedef struct packed { logic valid; nib_t data; state_t st; } pkt_t;
  typedef bit [1:0] b2_t;

  int fails = 0;
  int a [N], b [2][N+1];
  nib_t [2:0] n3;
  pair_t p;
  pair_t [1:0] pp;
  s8_t sm [2];
  mem_t m;
  mem_t mm [2];
  grid_t g;
  state_t [2:0] sts;
  pkt_t pa [4];
  pkt_t [3:0] pk;
  struct packed { logic [2:0] x; logic y; } [1:0] an;
  b2_t [1:0] bb;
  int i;
  logic comb;
  logic [7:0] d [4], sum;

  types1_sub u (.clk(1'b0), .d(d), .sum(sum));
  assign comb = pa[i].valid ^ pk[i].valid;

  task automatic check(input logic [31:0] got, input logic [31:0] want,
                       input int id);
    if (got !== want) begin
      $display("FAILED %0d: got %h want %h", id, got, want);
      fails++;
    end
  endtask

  function automatic s8_t neg(input s8_t x);
    return -x;
  endfunction

  function automatic pair_t swap(input pair_t x);
    swap[0] = x[1];
    swap[1] = x[0];
  endfunction

  initial begin
    // C-style sizes count up from zero
    a[0] = 1; a[1] = 2; a[2] = 4; a[3] = 8;
    i = 0; foreach (a[k]) i += a[k];
    check(i, 7, 1);
    b[1][3] = 5; b[2][0] = 9; check(b[1][3], 5, 2);
    i = 0; foreach (b[x, y]) i++;
    check(i, 8, 3);

    // Packed arrays of named types
    n3 = 12'habc; check(n3[2], 4'ha, 4); check(n3[0], 4'hc, 5);
    check(n3[1][3], 1, 6); check(n3[2:1], 8'hab, 7);
    p = 8'h12; check(swap(p), 8'h21, 8);
    pp = 16'h1234; check(pp[1], 8'h12, 9); check(pp[0][1], 4'h3, 10);
    check(pp[0][1][0], 1, 11);

    // Sign of the element type
    sm[0] = -4; check(sm[0] < 0, 1, 12); check(neg(sm[0]), 4, 13);

    // Unpacked array types
    m[2] = 8'h55; m[4] = 8'h66; check(m[2], 8'h55, 14);
    foreach (mm[x, y]) mm[x][y] = x * 16 + y;
    check(mm[1][3], 8'h13, 15); check(mm[0][2][1], 1, 16);
    foreach (g[x, y]) g[x][y] = x * 16 + y;
    check(g[1][2], 8'h12, 17);

    // Enumerations and structures as elements
    sts = 0; sts[1] = RUN; sts[2] = DONE;
    check(sts, 6'b111000, 18); check(sts[1] == RUN, 1, 19);
    foreach (pa[x]) pa[x] = 0;
    foreach (pa[x]) pa[x].data = x + 5;
    pa[2].st = DONE; pa[2].valid = 1;
    check(pa[2], 7'b1_0111_11, 20); check(pa[3].data, 8, 21);
    check(pa[2].data[1:0], 3, 22); check(pa[2].st, DONE, 23);
    i = 1; pa[i].data[2] = 0; check(pa[1].data, 2, 24);
    i = 9; pa[i].data = 15; check(pa[i].data, 4'bx, 25);
    check(pa[1].data, 2, 26);
    pk = 0; pk[3].data = 6; pk[0].st = RUN;
    check(pk, 28'h3000002, 27); check(pk[3].data, 6, 28);
    check(pk[3].data[2], 1, 29); check(pk[3][5:2], 6, 30);
    an = 0; an[1].x = 5; an[0].y = 1; check(an, 8'hA1, 31);

    // Two-state elements have no unknown values
    bb = 4'bx1x1; check(bb, 4'b0101, 32);

    // Non-blocking assignment to members
    i = 2; pa[i].data <= 9; pk[i].valid <= 1; #1;
    check(pa[2].data, 9, 33); check(pk[2].valid, 1, 34);

    // Members of an indexed element are in the sensitivity list
    check(comb, 0, 35); pa[2].valid = 0; #1 check(comb, 1, 36);
    i = 3; #1 check(comb, 0, 37);

    foreach (d[x]) d[x] = x * 2;
    #1 check(sum, 16, 38);

    if (fails == 0) $display("PASSED");
  end
endmodule
