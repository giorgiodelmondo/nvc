// Elements which are arrays or structures and all kinds of assignment
package pk; int cfg[string]; typedef struct packed {logic [3:0] a; logic b;} pt; int bypt[pt];
 function automatic int get(string s); return cfg.exists(s) ? cfg[s] : -1; endfunction
endpackage
interface ifc; int m[string]; int cnt; endinterface
module leaf #(int ID=0) (input logic clk); int hits[int]; always @(posedge clk) hits[ID]++; endmodule
module assoc3; import pk::*;
 logic clk=0; ifc i0(); 
 generate for (genvar g=0; g<3; g++) begin : gb int lm[int]; leaf #(g) l(clk); initial lm[g]=g*10; end endgenerate
 class node; int val; int tags[string]; static int reg_[int]; endclass
 class obj; node n; int kids[int][$]; endclass
 typedef enum {A,B,C} et; string nm[et]; 

 int sc[int]; logic [3:0] nib[logic [3:0]]; pt p; event ev; int fo[int]; longint lm; int two[int][int]; int q3[string][int][$];
 const int k = 5; int cc[bit]; shortreal sr[int]; time tt[int]; int un[int unsigned]; int fixed[string][2]; int fx2[2][int];
 task automatic tsk(output int o[int], input int n); for(int i=0;i<n;i++) o[i]=i*i; endtask
 task automatic io(inout int m[int]); m[100]=1; #1 m[101]=2; endtask
 function automatic void rf(ref int m[int]); foreach(m[i]) m[i]=-m[i]; endfunction
 initial begin node n; obj o; int r[int]; int res[int];
  cfg["a"]=1; $display("1 %0d %0d", get("a"), pk::get("zz"));
  p='{4'h3,1'b1}; bypt[p]=7; $display("2 %0d %p", bypt[5'b00111], bypt);
  i0.m["x"]=4; i0.cnt=i0.m.num(); $display("3 %0d %p", i0.cnt, i0.m);
  repeat(3) begin #1 clk=1; #1 clk=0; end
  $display("4 %p %p %p", gb[0].l.hits, gb[2].l.hits, gb[1].lm);
  n=new; n.val=3; n.tags["t"]=9; n.reg_[4]=5; $display("5 %p %p", n.tags, n.reg_);
  o=new; o.n=n; o.kids[2].push_back(8); o.n.tags["u"]=1; $display("6 %p %p %0d", o.kids, n.tags, o.n.tags.num());
  nm[B]="bee"; nm[A]="ay"; foreach(nm[e]) $write("7 %s=%s ", e.name(), nm[e]); $display("");
  nib[4'b1x0z]=3; $display("8 %p", nib);
  tsk(r,4); $display("9 %p", r); io(r); $display("10 %p", r); rf(r); $display("11 %p", r);
  two[1][2]=3; two[1][-1]=4; two[0][5]=6; $display("12 %p %0d %0d", two, two.num(), two[1].num());
  q3["a"][1].push_back(2); q3["a"][1].push_back(3); $display("13 %p %0d", q3, q3["a"][1][1]);
  cc[1]=2; cc[0]=1; $display("14 %p", cc); sr[1]=1.5; tt[2]=10; un[32'hffffffff]=1; un[0]=2; $display("15 %p %p %p", sr, tt, un);
  fixed["z"][1]=3; $display("16 %p", fixed); fx2[1][7]=8; $display("17 %p %0d", fx2, fx2[1].size());
  fixed["y"]='{4,5}; $display("18 %p %0d", fixed, fixed["y"][1]);
  fork begin sc[1]=1; end begin sc[2]=2; end join $display("19 %p", sc);
  res = '{1:1,2:2}; if (sc == res) $display("20 eq"); if (sc != r) $display("21 ne");
  $display("22 %s", $sformatf("%p", sc)); $display("23 ", sc[1],,sc[2]); 
  begin automatic string key = "q"; key = {key,"r"}; cfg[key]=5; cfg[{key,"s"}]=6; $display("24 %p", cfg); end
  $display("25 %0d %0d", sc[1+1], sc[sc[2]]); sc[sc[2]]=sc[1]+sc.num(); $display("26 %p", sc);
  case (sc[2]) 3: $display("27 three"); default: $display("27 bad"); endcase
  for (int i=0; sc.exists(i+1); i++) $write("28 %0d ", sc[i+1]); $display("");
  {sc[7], sc[8]} = 64'h0000000500000006; $display("29 %p", sc); sc[7] <<= 2; sc[8]--; ++sc[9]; $display("30 %p %0d", sc, sc[9]++ + 1);
  $display("31 %0d %0d", $size(sc), $bits(sc[1])); sc = '{default: 3}; $display("32 %p %0d %0d", sc, sc[4], sc.num()); sc[4]++; $display("33 %p", sc);
  res = r; res.delete(); $display("34 %0d %0d", r.num(), res.num()); 
  $display("35 %0d", r.exists(2) && r[2] < 0); assert (r.num() == 6) else $error("bad");
  sc.delete(); foreach (sc[i]) $display("bad"); if (!sc.first(lm)) $display("36 none");
  cfg.delete(); $display("37 %p %0d", cfg, cfg.size);
  $finish; end
endmodule
