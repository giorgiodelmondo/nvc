// The $bits system function: IEEE 1800-2023 section 20.6.2
module sub #(parameter W = 3, parameter type_w = $bits(logic [W-1:0]))
            (input logic [W-1:0] a, output int o);
  typedef struct packed { logic [W:0] x; bit y; } s_t;
  localparam S = $bits(s_t) + $bits(a);
  logic [$bits(s_t)-1:0] v;
  assign o = S * 1000 + $bits(v) * 10 + type_w;
endmodule

module bits1;
  typedef struct packed { logic a; logic [9:0] b; } p_t;
  typedef struct { logic a; int b; p_t c [2]; } u_t;
  typedef enum logic [2:0] { E0, E1 } e_t;
  typedef logic [3:0] m_t [0:7][2];
  localparam N = $bits(p_t);
  localparam R = 1.5;
  logic [N-1:0]    v;
  logic [N-1:0]    g[$bits(e_t)];
  logic [3:0][7:0] pa;
  p_t              ps;
  p_t              pm [4];
  m_t              m;
  int              calls = 0, errors = 0;
  int              o1, o2;
  real             r;

  sub u1 (.a(3'b0), .o(o1));
  sub #(.W($bits(v))) u2 (.a('0), .o(o2));

  function automatic int count(int x);
    calls++;
    return x;
  endfunction

  function automatic int size_of_arg(logic [11:0] x);
    logic [4:0] l [3];
    return $bits(x) * 100 + $bits(l);
  endfunction

  localparam F = size_of_arg(0);

  task check(input int n, input int got, input int expect);
    if (got !== expect) begin
      errors++;
      $display("FAIL %0d: got %0d expected %0d", n, got, expect);
    end
  endtask

  generate
    if ($bits(e_t) == 3) begin : gen
      logic [$bits(pa[0])-1:0] z;
    end
  endgenerate

  initial begin
    check(1, N, 11);
    check(2, $bits(int), 32);
    check(3, $bits(logic), 1);
    check(4, $bits(bit [6:0]), 7);
    check(5, $bits(longint unsigned), 64);
    check(6, $bits(real), 64);
    check(7, $bits(r), 64);
    check(8, $bits(u_t), 1 + 32 + 22);
    check(9, $bits(e_t), 3);
    check(10, $bits(E0), 3);
    check(11, $bits(m_t), 64);
    check(12, $bits(m), 64);
    check(13, $bits(m[0]), 8);
    check(14, $bits(m[0][1]), 4);
    check(15, $bits(m[0][1][2]), 1);
    check(16, $bits(pa), 32);
    check(17, $bits(pa[2]), 8);
    check(18, $bits(pa[2][3:1]), 3);
    check(19, $bits(ps.b), 10);
    check(20, $bits(pm), 44);
    check(21, $bits(pm[1]), 11);
    check(22, $bits({pa, ps}), 43);
    check(23, $bits(pa[0] + 16'h0), 16);
    check(24, $bits(pa == 0), 1);
    check(25, $bits(count(5)), 32);
    check(26, calls, 0);
    check(27, $bits(p_t [2:0]), 33);
    check(28, $bits(byte'(pa)), 8);
    check(29, $bits(5'(pa)), 5);
    check(30, $bits(R), 64);
    check(31, $bits(struct packed { logic [2:0] q; logic [4:0] w; }), 8);
    check(32, $bits(gen.z), 8);
    check(33, F, 1215);
    check(34, $bits(v++), 11);
    check(35, v === 11'bx, 1);
    check(36, $bits(g), 33);
    #1;
    check(37, o1, (5 + 3) * 1000 + 50 + 3);
    check(38, o2, (13 + 11) * 1000 + 130 + 11);
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
