// Functions with typedef arguments, output arguments, and no result:
// IEEE 1800-2023 section 13.4 and 13.5
module vfunc1;
  typedef logic [7:0] b_t;
  typedef struct packed { logic [3:0] a, b; } p_t;
  typedef enum logic [1:0] { A, B, C } e_t;
  int   errors = 0, n;
  int   q, r, s;
  p_t   p;
  e_t   e;
  logic [3:0] mem [4];
  logic [7:0] x, y, z;
  logic [7:0] cq, cr;

  function automatic b_t inc(b_t x);
    return x + 1;
  endfunction

  function automatic p_t swap(input p_t x);
    swap.a = x.b;
    swap.b = x.a;
  endfunction

  function automatic p_t swap2(p_t x);
    p_t r;
    r.a = x.b; r.b = x.a;
    return r;
  endfunction

  function automatic e_t next(e_t x, b_t [1:0] pair = 0);
    case (x)
      A: return B;
      B: return C;
      default: return pair[1] == 0 ? A : B;
    endcase
  endfunction

  function void add(int x);
    n = n + x;
  endfunction

  function void early(int x);
    if (x == 0) return;
    n = 100;
  endfunction

  function automatic void divmod(input int x, y, output int d, output int m);
    if (y == 0) begin
      d = -1;
      return;
    end
    d = x / y;
    m = x % y;
  endfunction

  function automatic int pop(inout logic [7:0] v, output logic none);
    none = v == 0;
    for (int i = 0; i < 8; i++)
      if (v[i]) begin
        v[i] = 0;
        return i;
      end
    pop = -1;
  endfunction

  // Constant function calling a function with an output argument
  function automatic int cf(int x);
    int d, m;
    divmod(x, 10, d, m);
    return d * 100 + m;
  endfunction
  localparam CF = cf(42);

  function automatic int sub(int a, int b = 7, int c = 0);
    return a - b + c * 1000;
  endfunction

  task store(input int i, output logic [3:0] o);
    o = i;
  endtask

  // Must not be sensitive to variables which are written by output arguments
  int runs = 0;
  function automatic void split(input logic [7:0] i, output logic [7:0] h, l);
    h = i >> 4;
    l = i & 15;
  endfunction
  always_comb begin
    split(x, cq, cr);
    runs++;
  end

  wire [7:0] w = inc(x);

  task check(input int num, input int got, input int expect);
    if (got !== expect) begin
      errors++;
      $display("FAIL %0d: got %0d expected %0d", num, got, expect);
    end
  endtask

  logic none;

  initial begin
    check(1, inc(4), 5);
    check(2, inc(255), 0);
    check(3, inc(12'hf01), 2);
    p = swap(8'h3c); check(4, p, 8'hc3);
    p = swap2(p); check(5, p, 8'h3c);
    e = next(B); check(6, e, 2);
    e = next(.x(C), .pair(16'h0100)); check(7, e, 1);
    n = 1; add(2); check(8, n, 3);
    early(0); check(9, n, 3);
    early(1); check(10, n, 100);
    divmod(42, 10, q, r); check(11, q, 4); check(12, r, 2);
    divmod(7, 0, q, r); check(13, q, -1); check(14, r, 0);
    divmod(.m(q), .d(r), .y(5), .x(17)); check(15, r, 3); check(16, q, 2);
    x = 8'b1010_0000;
    q = pop(x, none); check(17, q, 5); check(18, x, 8'b1000_0000);
    check(19, pop(x, none), 7); check(20, x, 0); check(21, none, 0);
    check(22, pop(x, none), -1); check(23, none, 1);
    check(24, CF, 402);
    check(25, sub(10), 3);
    check(26, sub(.b(1), .a(5)), 4);
    check(27, sub(10, .c(2)), 2003);
    check(28, sub(.a(1), .b()), -6);
    mem[2] = 0;
    store(.o(mem[2]), .i(9)); check(29, mem[2], 9);
    x = 8'ha5; #1;
    check(30, cq, 8'h0a); check(31, cr, 8'h05); check(32, w, 8'ha6);
    runs = 0;
    x = 8'h5a; #1;
    check(33, cq, 8'h05); check(34, cr, 8'h0a); check(35, runs, 1);
    void'(pop(x, none)); check(36, x, 8'h58);
    void'($clog2(3));
    check(37, $bits(swap(p)), 8);
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
