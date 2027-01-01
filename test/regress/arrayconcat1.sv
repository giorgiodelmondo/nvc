// Arrays as operands of unpacked array concatenations
package arrayconcat1_pkg;
  localparam int P[3] = '{10, 20, 30};
endpackage

module arrayconcat1_sub #(parameter int A[4] = '{0, 0, 0, 0}) ();
  function int get(int n);
    return A[n];
  endfunction
endmodule

module arrayconcat1;
  import arrayconcat1_pkg::*;

  typedef int pair_t[2];
  typedef string names_t[2];

  function automatic pair_t pair(int n);
    return '{n, n + 1};
  endfunction

  localparam int N = 2;
  localparam int A[2] = '{1, 2};
  localparam int D[2:0] = '{5, 6, 7};
  localparam int M[5] = {P, A};
  localparam int S[4] = {P[0:N-1], 32'd3, 32'd4};
  localparam int T[4] = {A[1:1], D[1:0], 8};
  localparam int F[4] = {pair(40), 7, 8};
  localparam int R[2][2] = {A, pair(3)};
  localparam int K[6] = '{N: 5, N + 1: 6, default: 9};

  arrayconcat1_sub #(.A({1, 2, N + 1, 4})) u1 ();

  int     x[3];
  int     k[4];
  string  s[3];

  initial begin
    if ($sformatf("%p", M) != "'{10,20,30,1,2}")
      $fatal(1, "M is %p", M);
    if ($sformatf("%p", S) != "'{10,20,3,4}")
      $fatal(1, "S is %p", S);
    if ($sformatf("%p", T) != "'{2,6,7,8}")
      $fatal(1, "T is %p", T);
    if ($sformatf("%p", F) != "'{40,41,7,8}")
      $fatal(1, "F is %p", F);
    if ($sformatf("%p", R) != "'{'{1,2},'{3,4}}")
      $fatal(1, "R is %p", R);
    if ($sformatf("%p", K) != "'{9,9,5,6,9,9}")
      $fatal(1, "K is %p", K);

    for (int i = 0; i < 4; i++) begin
      if (u1.get(i) != i + 1) $fatal(1, "u1.A[%0d] is %0d", i, u1.get(i));
    end

    x = {pair_t'{1, 2}, 3};
    if ($sformatf("%p", x) != "'{1,2,3}")
      $fatal(1, "x is %p", x);
    s = {"a", names_t'{"bc", "def"}};
    if (s[0] != "a" || s[1] != "bc" || s[2] != "def") $fatal(1, "s is %p", s);

    k = '{N - 1: 5, N + 1: 6, default: 0};
    if ($sformatf("%p", k) != "'{0,5,0,6}")
      $fatal(1, "k is %p", k);

    if ($bits("") != 8) $fatal(1, "got %0d", $bits(""));

    $display("PASSED");
  end
endmodule
