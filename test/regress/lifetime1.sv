// Constants, lifetime, and initialisation of variables declared in blocks:
// IEEE 1800-2023 sections 6.20.6 and 6.21
module lifetime1;
  const int C = 7;
  const logic [3:0] D = 4'hc, E = D + 1;
  logic clk = 0;
  int errors = 0;
  int n_static, n_reg, n_auto, n_loop;
  int g0, g1;

  function int next(input int step);
    static int count = 10;
    count = count + step;
    return count;
  endfunction

  function static int next2(input int step);
    static logic [7:0] count = 8'd1, other = 8'd100;
    count = count + step;
    other = other - 1;
    return {other, count};
  endfunction

  function automatic int sum(input int n);
    const int k = n * 2;
    automatic int s = k;
    longint l;
    byte b = -1;
    var logic [3:0] v;
    l = b;
    v = 1;
    return s + v + l;
  endfunction

  always @(posedge clk) begin : b1
    static int s = 3;
    integer r;
    automatic int a;
    s = s + 1;
    a = a + 1;
    if (r === 'x) r = 5;
    r = r + 1;
    n_static = s;
    n_reg = r;
    n_auto = a;
  end

  always @(posedge clk) begin
    n_loop = 0;
    for (int i = 0; i < 3; i++) begin
      automatic int once = 1;
      static int s = 0;
      once = once + i;
      s = s + 1;
      n_loop = n_loop + once + 100 * s;
    end
  end

  genvar i;
  for (i = 0; i < 2; i++) begin : g
    always @(posedge clk) begin
      static int s = i * 10;
      s = s + 1;
      if (i == 0) g0 = s; else g1 = s;
    end
  end

  task check(input int got, input int exp, input int id);
    if (got !== exp) begin
      $display("check %0d: %0d != %0d", id, got, exp);
      errors++;
    end
  endtask

  initial begin
    check(C, 7, 1);
    check(D, 12, 2);
    check(E, 13, 3);
    check(next(1), 11, 4);
    check(next(2), 13, 5);
    check(next2(1), {8'd99, 8'd2}, 6);
    check(next2(1), {8'd98, 8'd3}, 7);
    check(sum(4), 8, 8);
    check(sum(5), 10, 9);
    #1 clk = 1;
    #1 clk = 0;
    check(n_static, 4, 10);
    check(n_reg, 6, 11);
    check(n_auto, 1, 12);
    check(n_loop, 6 + 600, 13);
    check(g0, 1, 14);
    check(g1, 11, 15);
    #1 clk = 1;
    #1 clk = 0;
    check(n_static, 5, 20);
    check(n_reg, 7, 21);
    check(n_auto, 1, 22);
    check(n_loop, 6 + 1500, 23);
    check(g0, 2, 24);
    check(g1, 12, 25);
    if (errors == 0) $display("PASSED");
    else $fatal(1);
  end
endmodule
