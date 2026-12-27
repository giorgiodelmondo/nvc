module dyncast1;
  typedef enum bit [1:0] { A, B = 2, C } e_t;
  e_t          e, f, m[2];
  int          n;
  real         r;
  logic [31:0] w = 2;

  // The target is written and not read by the process
  always_comb if (!$cast(f, w)) f = A;

  initial begin
    n = $cast(e, 2);
    $display("%0d %s", n, e.name());
    n = $cast(e, 1);
    $display("%0d %s", n, e.name());
    if (!$cast(e, 6)) $display("6 is too large, still %s", e.name());
    if ($cast(m[1], 3)) $display("element %s", m[1].name());
    void'($cast(n, 17));
    $display("%0d", n);
    $cast(n, 2.7);
    $display("%0d", n);
    $cast(r, 5);
    $display("%.1f", r);

    #1 $display("%s", f.name());
    w = 3;
    #1 $display("%s", f.name());
    w = 'x;
    #1 $display("%s", f.name());

    $cast(e, 1);
    $display("after %s", e.name());
  end
endmodule
