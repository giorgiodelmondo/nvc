// Assignment patterns with a type, in more contexts, and with elements
// that are not a single bit: IEEE 1800-2023 section 10.9
module pattern3;
  typedef struct packed { logic v; logic [6:0] d; } e_t;
  typedef struct packed { e_t x; e_t y; logic [3:0] z; } n_t;
  typedef e_t [1:0] ea_t;
  localparam e_t P = '{v: 1, d: 7'h15};
  localparam n_t Q = '{x: P, y: '{default: 1}, z: 4'h9};
  localparam W = $bits(e_t'{1'b0, 7'h0});
  localparam logic [7:0] T [0:3] = '{8'h1, 8'h22, 8'h3, 8'h44};
  localparam e_t TE [1:0] = '{'{1, 2}, '{v: 0, d: 5}};
  int              errors = 0;
  e_t              e, f = '{v: 1, d: 3};
  n_t              n;
  ea_t             ea;
  logic [3:0][7:0] m;
  logic [0:2][3:0] u;
  logic [6:0]      i;
  wire e_t         w = '{v: 0, d: i};
  e_t              a;
  assign a = '{d: i + 1, v: 1};
  e_t              c;
  always_comb c = '{i[0], ~i};

  function automatic e_t mk(logic [6:0] d);
    return '{v: ^d, d: d};
  endfunction

  task check(input int num, input logic [63:0] got, input logic [63:0] expect);
    if (got !== expect) begin
      errors++;
      $display("FAIL %0d: got %h expected %h", num, got, expect);
    end
  endtask

  initial begin
    check(1, f, 8'h83);
    e = e_t'{1'b1, 7'h2}; check(2, e, 8'h82);
    e <= '{default: 0}; #1 check(3, e, 0);
    e <= #1 '{v: 1, default: 0}; #2 check(4, e, 8'h80);
    check(5, P, 8'h95);
    check(6, Q, 20'h95819);
    check(7, W, 8);
    n = '{'{1, 1}, '{0, 2}, 3}; check(8, n, 20'h81023);
    n = '{z: 4'hf, default: 0}; check(9, n, 20'h0000f);
    n = '{default: 1}; check(10, n, 20'h81811);
    ea = '{'{1, 5}, '{d: 6, v: 0}}; check(11, ea, 16'h8506);
    ea = '{default: 1}; check(12, ea, 16'h8181);
    m = '{8'h1, 8'h2, 8'h3, 8'h4}; check(13, m, 32'h01020304);
    m = '{default: 8'h55}; check(14, m, 32'h55555555);
    m = '{0: 8'haa, 3: 8'hbb, default: 0}; check(15, m, 32'hbb0000aa);
    u = '{0: 4'h1, 1: 4'h2, 2: 4'h3}; check(16, u, 12'h123);
    i = 7'h11; #1;
    check(17, w, 8'h11);
    check(18, a, 8'h92);
    check(19, c, 8'hee);
    e = mk(7'h7); check(20, e, 8'h87);
    check(21, T[0] + T[1] + T[3], 8'h67);
    check(22, {TE[1], TE[0]}, 16'h8205);
    check(23, {e_t'{1, 1}, 8'h2}, 16'h8102);
    i = 0; #1 check(24, {w, a, c}, 24'h00817f);
    check(25, e_t'{default: 1'b1} == 8'h81, 1);
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
