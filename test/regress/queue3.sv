module queue3;
  int q[$], d[], n, m, n2;
  string sq[$];
  int qq[$][$];
  logic clk = 0;
  real r[$];
  bit [70:0] w[$];
  wire empty;
  wire [31:0] first;
  assign empty = q.size() == 0;
  assign first = d.size() ? d[0] : 99;
  always_comb begin
    n = 0;
    foreach (q[i]) n += q[i];
  end
  always_comb begin
    automatic int t[$];
    t = q;
    t.push_back(5);
    m = t.sum();
  end
  function int qs();
    return q.size();
  endfunction
  always_comb n2 = qs();
  always @(q.size()) $display("%0t size %0d", $time, q.size());
  always @(posedge clk or sq[0]) $display("%0t clk %b sq0 %s", $time, clk,
      sq[0]);
  initial begin
    wait (q.size() != 0);
    $display("%0t wait1 %0d", $time, q[0]);
    wait (q.size() >= 3 && q[2] == 9);
    $display("%0t wait2 %p", $time, q);
    wait (q.size() == 0);
    $display("%0t wait3", $time);
  end
  initial begin
    wait (qq.size() > 0 && qq[0].size() > 1);
    $display("%0t qq %p", $time, qq);
  end
  initial forever begin
    @(q[1]);
    $display("%0t q[1] = %0d", $time, q[1]);
  end
  initial begin
    @(posedge w[0]);
    $display("%0t w %h", $time, w[0]);
    @(r.sum());
    $display("%0t r %p", $time, r);
    @(r.size() iff r.size() > 2) $display("%0t r %p", $time, r);
  end
  task automatic fill(ref int a[$]);
    a = '{7,8,9};
    #1 a[1] = 4;
  endtask
  task automatic one(ref int a);
    a = 11;
  endtask
  int b[$];
  always #10 begin
    #0 $strobe("%0t: %b %0d %0d %0d %0d %p", $time, empty, first, n, m, n2, q);
  end
  initial begin
    #1 q.push_back(1);
    b = q;
    b.push_back(3);
    #1 q[0] = 2;
    #1 q[1] = 5;
    #1 q.insert(0, 6);
    q[2] = 9;
    #1 q.delete();
    #1 q = b;
    #1 void'(q.pop_front());
    #1 fill(q);
    #1 q.reverse();
    #1 b = q;
    b[0] = 100;
    #1 q = {};
    q = {q, 1, 2};
    #1 one(q[0]);
    #1 q = '{};
    d = new[2];
    d[0] = 3;
    #1 d = '{1};
    #1 d.delete();
    #1 qq.push_back('{});
    #1 qq[0].push_back(1);
    #1 qq[0].push_back(2);
    #1 sq.push_back("a");
    #1 sq[0] = "b";
    #1 clk = 1;
    #1 sq.push_back("c");
    #1 w.push_back(0);
    #1 w[0] = 2;
    #1 w[0][0] = 1;
    #1 r.push_back(1.5);
    #1 r.push_back(0);
    r.push_back(2.5);
    #20 $finish;
  end
endmodule
