// More types from interfaces: enumerations, arrays, generate blocks, chains
interface cfg_if #(parameter int A = 2, parameter int B = A * 2);
  typedef logic signed [A-1:0] s_t;
  typedef union packed { logic [B-1:0] raw; logic [B-1:0] alt; } u_t;
  typedef enum { RED, GREEN = 5 } color_t;
  typedef real r_t;
  typedef string str_t;
  typedef s_t [B-1:0] arr_t;
  typedef logic [A-1:0] unp_t;
  color_t c;
endinterface
module leaf #(parameter type T = logic, parameter T INIT = '0) (output T q);
  initial q = INIT;
endmodule
int done;

module dut #(parameter int N = 1, A = 0, B = 0, parameter type Z = bit)
  (cfg_if p[N], input int k);
  typedef p[N-1].s_t s_t;
  typedef p[0].arr_t arr_t;
  typedef p[0].u_t u_t;
  typedef p[0].color_t color_t;
  typedef p[0].r_t r_t;
  typedef p[0].str_t str_t;
  s_t s; arr_t a; u_t u; color_t c; r_t r; str_t st; Z z;
  s_t q[$]; s_t dyn[]; int as[s_t];
  s_t lf;
  leaf #(.T(s_t), .INIT(-1)) l (lf);
  cfg_if #(.A($bits(s_t))) deep ();
  typedef deep.u_t u2_t;
  localparam int UB = $bits(u2_t);
  logic [UB-1:0] vec;
  class box; s_t v; function new(s_t x); v = x; endfunction endclass
  box b;
  int n;
  task automatic t(input s_t x, output s_t y); y = x - 1; endtask
  initial begin
    s = -1; a = '1; u.raw = 'h5; c = color_t'(5); r = 1.5; st = "hi";
    #1;
    q.push_back(s); dyn = new[2]; dyn[1] = s; as[s] = 3;
    b = new(s);
    t(s, s);
    if (s !== -2 || $bits(s_t) != A || $bits(arr_t) != A * B) $fatal(1, "s");
    if (u.alt !== 5 || c.name() != "GREEN" || r != 1.5 || st != "hi")
      $fatal(1, "values");
    if (UB != 2 * A || $bits(vec) != UB) $fatal(1, "deep");
    if (q[0] !== -1 || dyn[1] !== -1 || as[-1] != 3 || b.v !== -1)
      $fatal(1, "arrays");
    if (lf !== -1) $fatal(1, "leaf");
    for (s_t i = -2; i < 1; i++) n += i;
    if (n != -3) $fatal(1, "loop");
    done++;
  end
endmodule
module pack #(parameter int W = 0, parameter type p_t = logic)
  (input p_t i, output p_t o);
  word_if #(W) types ();
  typedef types.e_t e_t;
  e_t q;
  assign q = i;
  assign o.tag = q.tag;
  assign o.vld = q.vld;
endmodule

interface word_if #(parameter int W = 0);
  typedef struct packed { logic vld; logic [W-1:0] tag; } e_t;
  typedef logic [W-1:0] w_t;
endinterface

interface two_if #(parameter int W = 0);
  word_if #(W) word ();
  typedef word.e_t e_t;
  e_t e;
  logic [W-1:0] w;
endinterface

module gen (word_if a, two_if z);
  // Not analysed yet when the interface is declared later
  typedef z.word.w_t zw_t;
  localparam int ZW = $bits(zw_t);
  localparam type lp_t = a.w_t;
  lp_t [1:0] l;
  for (genvar i = 0; i < 2; i++) begin : g
    typedef a.w_t t;
    t q;
    initial begin
      typedef a.w_t u_t;
      static u_t v;
      q = '1;
      v = '1;
      #1 if (q !== 7'h7f || v !== q) $fatal(1, "gen");
      done++;
    end
  end
  function automatic int f();
    typedef a.w_t z_t;
    return $bits(z_t);
  endfunction
  initial if (f() != 7 || ZW != 5 || $bits(l) != 14) $fatal(1, "f");
endmodule

module intf12;
  cfg_if #(3) a[1] ();
  cfg_if #(4, 9) b[2] ();
  dut #(.A(3), .B(6)) u1 (.p(a), .k(1));
  dut #(.N(2), .A(4), .B(9)) u2 (.p(b), .k(1));
  cfg_if d ();
  defparam d.A = 7;
  typedef d.s_t d_t;
  virtual cfg_if #(.A(7)) vd;
  d_t x;

  word_if #(5) w5 ();
  typedef w5.e_t e_t;
  e_t e;
  e_t [1:0] es;
  assign e.vld = 1;
  assign e.tag = 3;
  for (genvar g = 0; g < 2; g++) begin : s
    pack #(.W(5), .p_t(e_t)) u (.i(e), .o(es[g]));
  end

  word_if #(7) w7 ();
  two_if #(5) two ();
  virtual two_if #(5) vt;
  gen ug (w7, two);

  initial begin
    #3 vd = d;
    vd.c = vd.RED;
    x = '1;
    vt = two;
    vt.w = 5'h1a;
    two.e = 6'h2a;
    if ($bits(d_t) != 7 || x !== -1 || d.c != 0) $fatal(1, "defparam");
    if (es !== 12'b100011100011) $fatal(1, "packed %b", es);
    if (two.e.tag !== 5'h0a || two.e.vld !== 1 || two.w !== 5'h1a) $fatal(1, "virtual");
    if (done != 4) $fatal(1, "done %0d", done);
    $display("PASSED");
  end
endmodule
