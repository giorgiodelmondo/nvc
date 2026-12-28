// Members, arguments, results, packages and processes which wait
package p;
  int pa[string];
  typedef int map_t[string];
  function automatic map_t mk(int n);
    map_t m; for (int i=0;i<n;i++) m[$sformatf("k%0d",i)]=i; return m;
  endfunction
  function automatic int tot(map_t m); foreach(m[k]) tot += m[k]; m.delete(); endfunction
  function automatic void add(ref map_t m, input string s); m[s]=99; endfunction
endpackage
module sub #(parameter N=3) (input int i);
  int la[int];
  always_comb la[i] = i*N;
  initial #11 $display("la %p", la);
endmodule
module assoc2;
  import p::*;
class C;
  int m[int];
  static string sm[int];
endclass
  C c, d;
  int mod[int]; int sum; int idx; int dflt[int] = '{1:5, default:-1};
  map_t x,y;  int k; string s; event ev;
  struct { int a[string]; int z; } st, st2;
  int arr[2][string]; int q[$][int]; int dd[string][]; 
  int da[][int];
  sub #(4) u(.i(idx));
  always_comb begin sum = 0; foreach (mod[i]) sum += mod[i]; end
  always @(mod.size()) $display("%0t mod changed %p", $time, mod);
  initial begin wait (mod.size() == 3); $display("%0t three", $time); end
  initial begin wait (mod[7] == 5); $display("%0t seven", $time); end
  initial begin
    $display("%p %0d %0d", dflt, dflt[1], dflt[2]);
    x = mk(3); y = x; y["k9"]=9; $display("%p %p %b %b", x, y, x==y, x!=y);
    y.delete("k9"); $display("%b %0d", x==y, tot(y)); $display("%p", y);
    add(x,"r"); $display("%p", x);
    pa["z"]=1; p::pa["y"]=2; $display("%p", p::pa);
    c = new; d = new; c.m[3]=4; c.m[3]++; $display("%p", c.m);
    st.a["q"]=1; st.z=3; st2=st; st2.a["r"]=2; $display("%p %p", st, st2);
    arr[1]["b"]=3; arr[0]["c"]=4; $display("%p", arr);
    q.push_back('{1:2}); q.push_back('{3:4,5:6}); q[0][9]=9; $display("%p", q);
    dd["u"]=new[3]; dd["u"][1]=7; $display("%p %0d", dd, dd["u"].size());
    da=new[2]; da[1][5]=6; $display("%p", da);
    #1 mod[1]=1; #1 mod[2]=2; #1 mod[7]=5; #1 $display("%0d", sum); mod.delete(1); #1 $display("%0d", sum);
    mod[2] = 20; #1 $display("%0d %p", sum, mod);
    idx=3; #1 idx=4; #1;
    if (!(mod.first(k))) $display("bad"); $display("%0d", k);
    if ("k1" inside {"k1"}) $display("%0d", mod[k] inside {[1:30]});
    dd.delete("nope"); dd["none"].delete(); $display("%p", dd);
    void'(mod.first(k));
    void'(q[1].last(k)); $display("%0d %0d", k, q[1].num());
    $display("%0d %0d %0d", mod.sum() with (item*2), mod.sum() with (int'(item.index)), mod.and());
    foreach (mod[i]) mod.delete(i); $display("%p", mod);
    fork automatic int l[int]; begin l[1]=1; #1 l[2]=2; end begin #2 $display("%p", l); end join
    $display("%0d %0d", $size(x), $bits(int));
  end
endmodule
