// Methods and indexes of the result of a function or a method
package p; typedef int qt[$]; function automatic qt g(int n); for(int i=0;i<n;i++) g.push_back(i*i); endfunction endpackage
module queue8; typedef int qt[$]; typedef int mt[string]; int q[$]='{4,9,2}; int m[string]; string s;
 function automatic qt f(int n); for(int i=0;i<n;i++) f.push_back(i+10); endfunction
 function automatic mt h(); h["a"]=1; h["b"]=5; endfunction
 function automatic string st(); return "hello"; endfunction
 initial begin
  $display("%0d %0d %0d", f(4).size(), f(4)[2], f(4)[$]);
  $display("%0d %0d %0d", q.max()[0], q.min()[0], q.find with (item>3)[1]);
  $display("%0d %0d %0d", p::g(3).size(), p::g(3)[2], p::g(4).sum());
  $display("%0d %0d %0d", h().num(), h()["b"], h().exists("c"));
  $display("%0d %p", q.max().size(), f(5).find with (item[0]));
  $display("%0d %s", st().len(), st().toupper());
  $display("%p", f(5)[1:2]);
  if (q.find_index with (item==9).size() == 1) $display("found");
  m["x"]=3; m["y"]=8; $display("%s %p", m.find_index with (item==8)[0], m.max());
  void'(f(3).size()); 
 end
 queue8b u();
endmodule
module queue8b; typedef struct {int x; string s;} rt; rt r[$]; string sq[$]; real rq[$]; logic [99:0] w[$]; byte signed b[$]; int z;
 typedef string sm[int]; function automatic sm fs(); fs[4]="abc"; endfunction
 initial begin #1; r='{'{1,"a"},'{5,"b"}}; sq='{"zz","aa"}; rq='{1.5,2.5}; w='{100'h1,100'hf0000000000000000}; b='{-1,-5};
 $display("%0d %s", r.find with (item.x>1)[0].x, r.max with (item.x)[0].s);
 $display("%s %s %f %h %0d", sq.max()[0], sq.min()[0], rq.max()[0], w.max()[0], b.min()[0]);
 $display("%s %0d", fs()[4], fs()[4].len());
 z = b.min()[0]; $display(z);
 $display("%p %0d", r.max with (item.x)[0], $bits(b.min()[0]));
end endmodule
