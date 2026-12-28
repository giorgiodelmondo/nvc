module dynarr5;
  // several dimensions, members, arrays of arrays, arguments of all directions
  typedef int da[];
  typedef int qi[$];
  typedef struct { int id; da d; string n; } rec;
  typedef struct { rec r; qi q[2]; logic [5:0] v; } outer;
  int a[][], b[4][], c[][3], e[$][$];
  rec rs[], r1, r2;
  outer o1, o2;
  qi mq[$];
  int g1[] = '{1,2,3};
  int g2[$] = '{4,5};
  static int fx[2:0] = '{7,8,9};
  function automatic void out3(output int x[], inout int y[$], input int z[],
      ref int w[]);
    x = new[2];
    x[0] = z[0];
    x[1] = z.size();
    y.push_back(z[1]);
    w[0] = 99;
    w = new[w.size()+1](w);
    w[w.size()-1] = 5;
  endfunction
  function automatic da mk(int n);
    mk = new[n];
    foreach (mk[i]) mk[i] = i * 2;
  endfunction
  function automatic qi mkq(int n);
    qi t;
    for (int i = 0; i < n; i++) t.push_front(i);
    return t;
  endfunction
  function automatic rec mkr(int n);
    mkr.id = n;
    mkr.d = mk(n);
    mkr.n = "rec";
  endfunction
  function automatic int sumall(int x[][]);
    sumall = 0;
    foreach (x[i,j]) sumall += x[i][j];
  endfunction
  function int stat(int n);
    static int s[$];
    s.push_back(n);
    return s.sum();
  endfunction
  task automatic tk(input int n, output int r[$]);
    int l[];
    l = new[n];
    foreach (l[i]) begin
      #1 l[i] = i;
    end
    r = l;
  endtask
  int o[], u[$], w[];
  int res[$];
  initial begin
    a = new[2];
    a[0] = '{1,2};
    a[1] = mk(3);
    $display("%p %0d", a, sumall(a));
    b[2] = mk(4);
    $display("%p", b);
    b[1] = b[2];
    b[1][0] = 8;
    $display("%p %p", b[1], b[2]);
    c = new[2];
    c[0] = '{1,2,3};
    c[1][2] = 6;
    $display("%p %0d %0d", c, $size(c), $size(c,2));
    e.push_back(mkq(3));
    e.push_back('{7});
    e[0].push_back(5);
    $display("%p", e);
    r1 = mkr(3);
    r2 = r1;
    r2.d[0] = 50;
    r2.id = 1;
    $display("%p %p", r1, r2);
    rs = new[2];
    rs[0] = r1;
    rs[1].d = '{9};
    rs[1].n = {"a", "b"};
    rs[0].d[1]++;
    $display("%p %p", rs, r1);
    o1.r = r2;
    o1.q[1] = '{3,4};
    o1.v = 6'b1x1;
    o2 = o1;
    o2.q[1].delete(0);
    o2.r.d.delete();
    $display("%p", o1);
    $display("%p", o2);
    w = '{1,2};
    u = '{0};
    out3(o, u, g1, w);
    $display("%p %p %p", o, u, w);
    $display("%0d %0d %0d", stat(1), stat(2), stat(3));
    tk(3, res);
    $display("%p %0t", res, $time);
    $display("%p %p", g1, g2);
    g1 = fx;
    fx = '{1,2,3};
    $display("%p %0d", g1, g1[0]);
    fx = g1;
    $display("%0d %0d", fx[2], fx[0]);
    $display("%0d %0d %0d %0d %0d", $size(g1), $left(g1), $right(g1),
        $high(g1), $low(g1));
    g1 = {g1, 100, g1};
    $display("%p", g1);
    g1 = {};
    $display("%0d %p", g1.size(), g1);
    mq.push_back(g2);
    mq[0].push_back(1);
    mq = {mq, mq};
    mq[1][0] = 77;
    $display("%p", mq);
    foreach (mq[i]) foreach (mq[i][j]) $write("%0d,", mq[i][j]);
    $display;
  end
endmodule
