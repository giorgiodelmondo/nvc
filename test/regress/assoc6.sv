// Types which are parameters of the module
module sub #(parameter type K=int, parameter type V=int, parameter W=8) (); V m[K]; int n[logic [W-1:0]]; K k; V v; typedef V mt[K]; mt q; logic [W-1:0] w;
 initial begin m[k]=v; #1 $display("%p %0d", m, m.num()); foreach (m[i]) $display("%p", i); w='1; n[w]=1; n[w+1]=2; $display("%p", n); q=m; $display("%p",q); if (n.first(w)) $display("%0d", w); end endmodule
module assoc6; sub a(); sub #(string, logic [3:0], 100) b(); typedef enum {X,Y} e; sub #(.K(e), .V(string), .W(4)) c(); endmodule
