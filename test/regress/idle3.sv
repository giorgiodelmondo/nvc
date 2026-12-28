// Clocked processes which use a dynamic array must always be executed
module idle3;
  typedef struct { int a; int q[$]; } rec;
  typedef int list[$];

  logic clk = 0;
  int q[$], d[], r1 = 0, r2 = 0, r3 = 0, r4 = 0, r5 = 0, r6 = 0;
  int count = 0, expect_size = 0;
  list lists[2];
  rec r;

  function int front();
    return q.size() > 0 ? q[0] : -1;
  endfunction

  function int second(input int x);
    int tmp[$];
    tmp = lists[1];
    return tmp.size() + x;
  endfunction

  always #5 clk = ~clk;

  always @(posedge clk) r1 <= q.size();
  always @(posedge clk) if (d.size() > 1) r2 <= d[1];
  always @(posedge clk) r3 <= r.q.sum();
  always @(posedge clk) r4 <= front();
  always @(posedge clk) r5 <= second(1);
  always @(posedge clk) r6 <= 7 inside {q};
  always @(posedge clk) lists[0].push_back(1);
  always @(posedge clk) begin
    automatic int copy[$] = q;
    copy.push_back(1);
    count <= copy.size();
  end

  task check(input int e1, e2, e3, e4, e5, e6, e7);
    // Many cycles without any change of a signal
    repeat (20) @(negedge clk);
    if (r1 !== e1 || r2 !== e2 || r3 !== e3 || r4 !== e4 || r5 !== e5
        || r6 !== e6 || count !== e7) begin
      $display("FAILED %0d %0d %0d %0d %0d %0d %0d at %0t", r1, r2, r3, r4,
               r5, r6, count, $time);
      $finish;
    end
  endtask

  initial begin
    check(0, 0, 0, -1, 1, 0, 1);
    q.push_back(7);
    check(1, 0, 0, 7, 1, 1, 2);
    q[0] = 8;
    d = '{1, 2};
    check(1, 2, 0, 8, 1, 0, 2);
    d[1] = 3;
    r.q = '{4, 5};
    check(1, 3, 9, 8, 1, 0, 2);
    r.q[1] = 6;
    lists[1].push_front(0);
    check(1, 3, 10, 8, 2, 0, 2);
    q = {};
    check(0, 3, 10, -1, 2, 0, 1);
    if (lists[0].size() != 120)
      $display("FAILED %0d", lists[0].size());
    else
      $display("PASSED");
    $finish;
  end
endmodule
