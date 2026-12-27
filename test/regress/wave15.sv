// Verilog objects of all types in a waveform file
package wave15_pkg;
  typedef enum logic [1:0] {IDLE, RUN, STOP = 2'd3} state_t;
  typedef logic [7:0] byte_t;
endpackage

module sub import wave15_pkg::*; (input int n, input state_t st,
                                  input logic [1:0] raw, output byte_t y);
  assign y = byte_t'(n) + raw;
endmodule

module wave15;
  import wave15_pkg::*;
  typedef struct packed { logic [3:0] a; bit b; } pair_t;
  typedef union packed { logic [4:0] v; pair_t p; } both_t;
  typedef enum { RED, GREEN = 5, BLUE } colour_t;
  typedef struct {
    state_t     st;
    byte_t      d;
    int         tab [2];
    struct { logic v; pair_t p; } in;
  } rec_t;

  bit                b;
  bit [3:0]          bv;
  byte               by;
  shortint           si;
  int                i;
  int unsigned       u;
  longint            l;
  time               t;
  real               r;
  shortreal          sr;
  realtime           rt;
  byte_t             td;
  state_t            st;
  colour_t           c;
  logic [1:0][3:0]   m2;
  pair_t             p;
  pair_t [1:0]       pa;
  state_t [1:0]      ea;
  both_t             un;
  rec_t              rec;
  wire byte_t        y;
  string             s;
  event              ev;
  int                dyn [];

  sub u1 (.n(i), .st(st), .raw(st), .y(y));

  initial begin
    s = "hello";
    #1;
    b = 1; bv = 4'd9; by = -8'sd2; si = -16'sd3; i = 5; u = 32'hffff_ffff;
    l = -64'sd1; t = 64'd77; r = 1.5; sr = 0.25; rt = 2.5; td = 8'h5a;
    st = RUN; c = GREEN; m2 = 8'hc3; p = '{a: 4'd6, b: 1'b1};
    pa = 10'b10011_01100; ea = {STOP, IDLE}; un.v = 5'h15;
    rec.st = IDLE; rec.d = 8'h81; rec.tab[0] = 3; rec.tab[1] = 4;
    rec.in.v = 1'b1; rec.in.p = 5'h1f;
    -> ev;
    #1;
    st = state_t'(2'd2); c = colour_t'(3); rec.st = STOP;
    rec.d[0] = 1'b0; rec.in.p.a = 4'd0;
    #1;
    st = state_t'(2'bx1); rec.st = state_t'(2'bzz); c = BLUE; r = -2.0;
    $display("PASSED");
  end
endmodule
