package p;
  int q[$] = '{1,2};
  int d[];
  int dd[2][$];
  typedef struct {int a[$]; int b;} st;
  st s;
  real r[$];
  string n[$] = '{"a","b"};
  function automatic void add(int i);
    q.push_back(i);
    s.a.push_back(i);
    dd[1].push_back(i);
  endfunction
  function int cnt();
    static int c[$];
    c.push_back(1);
    return c.size();
  endfunction
endpackage
int uq[$];
int ud[] = '{4,5};
module sub import p::*;
  ();
  initial #1 begin
    add(7);
    q[0] = 9;
    uq.push_back(3);
  end
endmodule
module queue2;
  import p::*;
  sub u();
  sub u2();
  initial begin
    d = new[2];
    #2 $display("%p %p %p %p", q, d, dd, s);
    $display("%p %p %p", uq, ud, n);
    $display("%0d %0d", cnt(), cnt());
    r.push_back(1.5);
    $display("%p %0d", p::r, $size(p::q));
    foreach (p::q[i]) $write("%0d ", p::q[i]);
    $display;
    $display("%0d", p::q.sum());
  end
endmodule
