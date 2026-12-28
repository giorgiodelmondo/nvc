// Nested arrays, methods of section 7.12 and unknown indexes
module assoc4; int m[string]; int q[$]; string s="k"; int n; int un[*]; logic [3:0] i4; int d2[int][$]; int m2[string]; bit b; mailbox #(int) mb; int o[int]; string os[string];
 function automatic int f(int m[string]); return m.num(); endfunction
 typedef struct {int a; int m[int];} st; st sa[int]; st sq[$]; st t1; int fa[3]; event e; int ar[int][3];
 typedef int inner_t[string]; inner_t outer[string]; int da[][string]; 
 initial begin
  m["a"]=1; $display("1 %0d", m.exists("a") && m["a"]==1); $display("2 %0d", m.exists("b") && m["b"]==1);
  un[5]=1; un[8'h5]=2; un["a"]=3; un[64'hffffffffffffffff]=4; $display("3 %p %0d", un, un.num()); un.delete(5); $display("4 %0d %0d", un.exists(5), un.exists(97));
  sa[3].m[4]=5; sa[3].a=1; sa[1].m[9]=1; $display("5 %p", sa); t1=sa[3]; t1.m[4]=6; $display("6 %p %p", sa[3], t1);
  sq.push_back(t1); sq[0].m.delete(4); $display("7 %p %p", sq, t1);
  ar[7][1]=3; ar[7][2]+=4; fa=ar[7]; $display("8 %p %p", ar, fa); ar[8]=fa; ar[8][0]=9; $display("9 %p", ar);
  outer["x"]["y"]=1; outer["x"]["z"]=2; outer["w"]=outer["x"]; outer["w"].delete("y"); $display("10 %p %0d", outer, outer["x"].exists("y"));
  foreach (outer[i]) foreach (outer[i][j]) $write("11 %s.%s ", i, j); $display("");
  da=new[2]; da[0]["a"]=1; da=new[3](da); $display("12 %p", da);
  $display("13 %0d", f('{"a":1,"b":2,"c":3})); $display("14 %0d", f(m));
  os["a"]="hello"; os["b"]={os["a"]," w"}; $display("15 %p %0d %s", os, os["b"].len(), os["b"].substr(0,2)); os["a"][0]="J"; $display("16 %s", os["a"]);
  if (os.first(s)) $display("17 %s", s); while (os.next(s)) $display("18 %s", s);
  $display("19 %p", os.find with (item=="Jello")); $display("20 %p", os.find_index with (item.len()>5)); $display("21 %p", os.find_first_index(x) with (x!="")); 
  q=m.find with (item==1); $display("22 %p %0d", q, m.product()); m["b"]=1; $display("23 %p %p", m.unique(), m.unique_index()); 
  $display("24 %0d", m.sum(x) with (x*10)); $display("25 %p", m.min()); 
  n = 0; foreach(m[k]) begin if (k=="b") break; n++; end $display("26 %0d", n);

  $display("27 %p", b ? m : m2); $display("28 %0d", m2.size()); m2 = b ? m2 : m; $display("29 %0d", m2 == m);
  void'(m2.exists("a")); m2.delete("a"); $display("30 %b", m2===m); $display("31 %b", 1 inside {o});
  o='{1:7,2:8}; $display("32 %b %b", 8 inside {o}, 1 inside {o}); 
  i4=4'bx; $display("33 %0d", o[i4]); $display("34 %0d", o.exists(i4)); o.delete(i4); $display("35 %p", o);
  $finish; end
endmodule
