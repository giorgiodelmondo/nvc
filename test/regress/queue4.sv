interface bus;
  int q[$];
  task put(int v);
    q.push_back(v);
  endtask
  task get(output int v);
    wait (q.size() > 0);
    v = q.pop_front();
  endtask
endinterface
module queue4;
  int q[$], n, a[$], c[$];
  logic [3:0] idx = 0;
  typedef struct {int a; int b;} st;
  st s[$];
  wire [31:0] w = s.size() ? s[idx].b : 0;
  bus b();
  always_comb n = q.sum() with (item + idx);
  always_comb begin
    a = {};
    foreach (q[i]) a.push_back(q[i] * 2);
  end
  always_comb begin
    c = a;
    c.push_back(1);
  end
  always @(n, w) $display("%0t n=%0d w=%0d %p %p", $time, n, w, a, c);
  task automatic one(ref int a);
    a = 11;
  endtask
  task automatic setb(ref st x);
    x.b = 77;
  endtask
  initial begin
    int v;
    repeat (3) begin
      b.get(v);
      $display("%0t got %0d", $time, v);
    end
  end
  initial begin
    int v;
    repeat (3) begin
      b.get(v);
      $display("%0t got2 %0d", $time, v);
    end
  end
  initial begin
    #1 q = '{1,2};
    #1 one(q[0]);
    #1 idx = 1;
    s.push_back('{1,2});
    #1 s.push_back('{3,4});
    #1 s[1].b = 5;
    #1 #5 q.push_back(5);
    #1 b.put(4);
    b.put(5);
    #1 b.put(6);
    #1 b.put(7);
    b.put(8);
    b.put(9);
    #1 $finish;
  end
endmodule
