// The initial value of a static variable is only assigned once: see
// 1800-2023 section 6.21
package static2_pack;
  task next(output int r);
    int n = 100;
    n++;
    r = n;
  endtask
endpackage

module static2_sub #(parameter W = 4);
  function logic [W-1:0] count();
    logic [W-1:0] v = W - 1;
    v++;
    return v;
  endfunction

  typedef enum { A = 3, B } e_t;
  function e_t latch(input bit set);
    e_t e = B;
    if (set) e = A;
    return e;
  endfunction

  function real half();
    real x = -1.5;
    x += 1;
    return x;
  endfunction

  // Evaluated in each call as it depends on an argument
  function int twice(input int i);
    int m = i * 2;
    m++;
    return m;
  endfunction
endmodule

module static2;
  import static2_pack::*;

  static2_sub #(4) u1 ();
  static2_sub #(8) u2 ();

  int fails = 0, r, q[$];

  task check(input int line, got, expect_);
    if (got !== expect_) begin
      $display("line %0d: got %0d, expected %0d", line, got, expect_);
      fails = fails + 1;
    end
  endtask

  task static explicit_(output int r);
    int a = 0;
    a++;
    r = a;
  endtask

  function automatic int auto_(input int k);
    int a = 1;
    static int b = 10;
    a += k;
    b += k;
    return a + b;
  endfunction

  // Constant function
  function int power(input int k);
    int n = 1;
    repeat (k) n = n * 2;
    return n;
  endfunction
  localparam P = power(3);

  initial begin
    parameter [3:0] X = 4'b000x;

    explicit_(r); explicit_(r); check(`__LINE__, r, 2);
    next(r); next(r); check(`__LINE__, r, 102);
    void'(u1.count()); check(`__LINE__, u1.count(), 5);
    check(`__LINE__, u2.count(), 8);
    check(`__LINE__, u1.latch(0), 4);
    check(`__LINE__, u1.latch(1), 3);
    check(`__LINE__, u1.latch(0), 3);
    void'(u1.half()); check(`__LINE__, u1.half() == 0.5, 1);
    check(`__LINE__, u1.twice(3), 7);
    check(`__LINE__, u1.twice(3), 7);
    check(`__LINE__, auto_(1), 13);
    check(`__LINE__, auto_(1), 14);
    check(`__LINE__, P, 8);
    check(`__LINE__, $isunknown(X), 1);

    repeat (3) begin
      int n = 5;
      automatic int m = 5;
      n++;
      m++;
      q.push_back(n);
      q.push_back(m);
    end
    check(`__LINE__, q[0], 6);
    check(`__LINE__, q[4], 8);
    check(`__LINE__, q[5], 6);

    if (fails == 0) $display("PASSED");
  end
endmodule
