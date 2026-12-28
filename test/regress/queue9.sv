// Arrays in other instances
module sub; int q[$]; int m[string]; int d[]; struct {int a; int qq[$];} s; int fx[2][$];
 initial begin q='{1,2,3}; m["a"]=4; d=new[2]; s.qq='{7,8}; fx[1]='{5}; end endmodule
module queue9; sub u1(); sub u2[2](); int l[$]; int k; string str;
 function automatic int cnt(int x[$]); return x.size(); endfunction
 initial begin #1;
  $display("%0d %0d %0d", u1.q.size(), u1.q[0], 3);
  $display("%0d %0d %0d %0d", u1.m.num(), u1.m.size, u1.m["a"], u1.d.size());
  $display("%p %p %p", u1.q, u1.m, u1.s);
  $display("%0d %p", u1.s.qq.size(), u1.s.qq);
  $display("%0d %p %0d", u1.fx[1].size(), u1.fx, u1.fx[1][0]);
  u1.q[1]=20; u1.m["z"]=9; u1.m["a"]++;  $display("%p %p", u1.q, u1.m);
  l=u1.q; l.push_back(6); $display("%p %p %0d", l, u1.q, cnt(u1.q));
  foreach (u1.q[i]) $write("%0d ", u1.q[i]); $display("");

  u2[1].q[0]=77; $display("%p %p", u2[0].q, u2[1].q);
  $display("%0d", $size(u1.q));
  if (u1.q.size()>3) $display("big");
 end endmodule
