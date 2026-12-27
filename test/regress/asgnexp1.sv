// Assignments used as expressions, see 1800-2023 section 11.3.6
module asgnexp1;
  typedef struct packed { logic [3:0] h, l; } pair_t;
  typedef enum logic [1:0] {A, B, C} enum_t;

  int b, c, n, i, arr [4], cnt, errors;
  logic [3:0] a4;
  logic signed [3:0] s4;
  logic [7:0] x, y, z, m [2];
  logic [1:0] u, v;
  bit [3:0] b4;
  real r;
  string s;
  pair_t p;
  enum_t e, f;
  logic clk = 0;
  logic [7:0] sum;
  int k;

  function automatic int fn(input int x);
    int l;
    if ((l = x * 2) > 5) return l;
    return (l += 1) - 100;
  endfunction

  function automatic int idx();
    cnt++;
    return 1;
  endfunction

  localparam int Q = fn(4);

  task automatic check(input int num, input logic ok);
    if (!ok) begin
      $display("FAILED %0d", num);
      errors++;
    end
  endtask

  always @(posedge clk) sum <= (k = k + 1) + 10;

  always_comb z = (y = x + 1) * 2;

  initial begin
    b = (c = 4) + 1;
    check(1, b == 5 && c == 4);
    n = 0; c = 4;
    while ((c = c - 1) > 0) n += c;
    check(2, n == 6 && c == 0);
    b = 5;
    if ((b += 2) != 7) check(3, 0);
    // The value has the type and size of the target
    b = (a4 = 8'hf5) + 8'h10;
    check(4, a4 == 5 && b == 'h15);
    b = (s4 = 4'hc);
    check(5, b == -4);
    a4 = (x = (sum = 8'h3c));
    check(6, a4 == 4'hc && x == 8'h3c && sum == 8'h3c);
    b = (arr[(i = 2)] = 9) + (arr[1] = 3);
    check(7, b == 12 && i == 2 && arr[2] == 9 && arr[1] == 3);
    b = (p = 8'h00);
    b = (p.h = 4'h9);
    check(8, b == 9 && p == 8'h90);
    b = (p.l[2:1] = 2'b11);
    check(9, b == 3 && p == 8'h96);
    b = ({u, v} = 4'b1001);
    check(10, u == 2 && v == 1 && b == 9);
    r = (b = 3) / 2;
    check(11, r == 1.0);
    r = (r = 3.75) * 2;
    check(12, r == 7.5);
    b = (c = 3.7);
    check(13, b == 4 && c == 4);
    check(14, (b4 = 4'bx1z1) === 4'b0101);
    check(15, (e = f.next()) == B && e == B);
    f = (e = C);
    check(16, f == C);
    check(17, fn(1) == -97 && fn(5) == 10 && Q == 8);
    b = 1;
    c = (b <<= 3) | 1;
    check(18, b == 8 && c == 9);
    b = 0;
    c = 0 && (b = 1);
    check(19, b == 0 && c == 0);
    c = 1 ? (b = 5) : (b = 6);
    check(20, b == 5 && c == 5);
    do n = (b -= 1); while (b > 2);
    check(21, n == 2);
    m[0] = 8'hff;
    x = (m[0][3:0] = 4'h2) + 1;
    check(22, m[0] == 8'hf2 && x == 3);
    case ((c = 2))
      2: ;
      default: check(23, 0);
    endcase
    a4 = 5;
    check(24, $bits((a4 = 3)) == 4 && a4 == 5);
    p = (p = '{h: 1, l: 2});
    check(25, p == 8'h12);
    check(26, (s = "abc") == "abc" && s.len() == 3);
    for (int j = 0; (c = j) < 3; j++) n = c;
    check(27, n == 2 && c == 3);

    // Expressions in the target are evaluated once
    arr = '{0, 1, 2, 3};
    b = (arr[idx()] += 4);
    check(28, b == 5 && arr[1] == 5 && cnt == 1);
    arr[idx()] += 4;
    arr[idx()]++;
    check(29, arr[1] == 10 && cnt == 3);
    i = 0;
    arr[i++] += 7;
    arr[++i]--;
    m[(b = 1)] = 3;
    m[(b = 0) + 1][(c = 0) +: 4] ^= 1;
    check(30, i == 2 && arr[0] == 7 && arr[2] == 1 && m[1] == 2);

    x = 3;
    #1 check(31, y == 4 && z == 8);
    clk = 1;
    #1 check(32, sum == 11 && k == 1);
    c = 0;
    fork
      #1 b = 6;
      wait ((c = b + 1) > 6) check(33, c == 7);
    join

    if (errors == 0) $display("PASSED");
  end
endmodule
