module dynarr6;
  typedef int iq[$];
  int d[], q[$];
  logic [7:0] l[];
  logic [1:0] x2;
  int i;
  struct { int m[$]; int z; } st;
  task automatic slow(ref int e);
    #5 e = e + 100;
  endtask
  task automatic slowq(ref int e[$]);
    #5 e.push_back(77);
  endtask
  function automatic int fact(int n);
    int p[];
    p = new[n+1];
    p[0] = 1;
    for (int i = 1; i <= n; i++) p[i] = p[i-1] * i;
    return p[n];
  endfunction
  function automatic int qc(int n);
    int p[$];
    for (int i = 0; i < n; i++) p.push_front(i);
    return p.sum() + p[0];
  endfunction
  localparam F = fact(5);
  localparam Q = qc(4);
  logic [F-1:0] vec;
  if (Q == 9) initial $display("gen ok");
  task automatic worker(int n);
    int loc[$];
    for (int k = 0; k < n; k++) begin
      loc.push_back(k);
      #1;
    end
    $display("w%0d %p", n, loc);
  endtask
  task static stk;
    int s[$];
    s.push_back(s.size());
    $display("static %p", s);
  endtask
  always @(posedge x2[0]) begin
    automatic int a[$] = '{1};
    a.push_back(d.size());
    $display("alw %p", a);
  end
  initial begin
    $display("%0d %0d %0d", $bits(vec), F, Q);
    d = new[3];
    l = new[2];
    x2 = 2'bxx;
    d[x2] = 5;
    $display("%p %0d %h", d, d[x2], l[x2]);
    d[-1] = 4;
    d[3] = 1;
    $display("%p %0d", d, d[-1]);
    q[2] = 1;
    q[0] = 1;
    $display("%p", q);
    i = q.pop_back();
    i = q.pop_back();
    $display("%0d", i);
    i = q.pop_front();
    q.insert(5, 1);
    q.delete(3);
    $display("%p %0d", q, q[$]);
    d = '{1,2,3};
    fork
      slow(d[1]);
      begin
        #1 d[0] = 9;
        d[1] = 20;
      end
    join
    $display("%p", d);
    q = '{1};
    fork
      slowq(q);
      begin
        #1 q.push_back(5);
        #1 q.push_front(0);
      end
    join
    $display("%p", q);
    fork
      worker(2);
      worker(4);
      worker(3);
    join
    for (int k = 0; k < 3; k++) fork
      automatic int c[$] = '{k, k+1};
      begin
        #(k+1) c.push_back(k);
        $display("f %p", c);
      end
    join_none
    #10 stk;
    stk;
    x2 = 1;
    #1;
    repeat (2) begin
      automatic iq t = '{3};
      t.push_back(4);
      $display("%p", t);
    end
    st.m.push_back(3);
    st.z = 2;
    $display("%p", st);
  end
endmodule
