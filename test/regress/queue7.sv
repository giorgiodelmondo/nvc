package pq;
  int pk[$];
endpackage
module child #(parameter N = 1) (input logic clk);
  int q[$];
  int seen = 0;
  always_ff @(posedge clk) q.push_back(N);
  always_comb seen = q.size();
endmodule
module queue7;
  import pq::*;
  typedef struct { int a; string s; } st;
  st sq[$];
  logic clk = 0;
  int da[], ca[4], total, n;
  int qa[$], qb[$];
  string str;
  child #(3) c1(clk);
  child #(5) c2(clk);
  for (genvar g = 0; g < 2; g++) begin : gen
    int gq[$];
    initial #(30+g) gq.push_back(g);
    always_comb if (gq.size() > 0) $display("gen%0d %p", g, gq);
  end
  always_comb begin
    total = 0;
    foreach (da[i]) total += da[i];
    foreach (ca[i]) total += ca[i];
  end
  always_latch if (qa.size() > 2) n = qa[2];
  always @(da.size() or posedge clk) $display("%0t ev %0d %b", $time,
      da.size(), clk);
  always @* str = sq.size() ? sq[$].s : "none";
  function automatic void f(ref int x[$], output int y[$]);
    x.push_back(9);
    y = x;
    y.push_back(1);
  endfunction
  task automatic waiter(int k);
    wait (qa.size() >= k);
    $display("%0t waiter %0d", $time, k);
  endtask
  initial begin
    fork
      waiter(1);
      waiter(3);
      begin
        waiter(99);
      end
    join_any
    $display("%0t any", $time);
    disable fork;
  end
  initial begin
    automatic bit ok = 0;
    fork
      begin
        wait (qb.size() == 2 && qb[1] == 1);
        ok = 1;
      end
      #50;
    join_any
    $display("%0t ok %b", $time, ok);
  end
  initial begin
    #1 da = new[2];
    da[1] = 4;
    #0 $display("t %0d", total);
    ca[2] = 3;
    #0 $display("t %0d", total);
    #1 da = ca;
    #0 $display("t %0d", total);
    da[0]++;
    #0 $display("t %0d", total);
    #1 f(qa, qb);
    #1 $display("%p %p", qa, qb);
    qa = {1,2,3};
    #1 $display("n %0d", n);
    qa[2] = 8;
    #0 $display("n %0d", n);
    qa.sort with (-item);
    #0 $display("n %0d", n);
    qa = qa;
    qa = qb;
    qb = qa;
    #0 $display("%p %p", qa, qb);
    sq.push_back('{1, "one"});
    #0 $display(str);
    sq[0].s = "uno";
    #0 $display(str);
    sq.delete();
    #0 $display(str);
    #1 repeat (2) begin
      #1 clk = 1;
      #1 clk = 0;
    end
    $display("%0d %0d", c1.seen, c2.seen);
    #60 $finish;
  end
endmodule
