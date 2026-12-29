// Abstract classes, lists of objects, extern methods and copies
package cp; virtual class shape; protected int id; static int cnt=0; function
   new(int i=0); id=i; cnt++; endfunction pure virtual function int area();
   virtual function string nm(); return "shape"; endfunction function int
   get(); return id*1000+area(); endfunction endclass
class sq extends shape; int s; function new(int s, int i=5); super.new(i);
   this.s=s; endfunction function int area(); return s*s; endfunction
   function string nm(); return {super.nm(),":sq"}; endfunction endclass
class node; int v; node nx; const int k=3; typedef enum {X,Y} t; function
   new(int v); this.v=v; endfunction extern function int len(); extern task
   slow(int d); endclass
function int node::len(); return nx==null ? 1 : 1+nx.len(); endfunction task
   node::slow(int d); #d v+=d; endtask endpackage
module class14; import cp::*; sq a; shape b; node h; shape arr[$]; node
   m[string]; int t; initial begin a=new(4); b=a; if
   (b.area()!=16||b.nm()!="shape:sq"||b.get()!=5016)
   $display("FAILED 1 %0d",b.get()); arr.push_back(b); begin sq z=new(2,1);
   arr.push_back(z); end if (arr.size!=2) $display("FAILED ");
   foreach(arr[i]) t+=arr[i].area(); if (t!=20||shape::cnt!=2)
   $display("FAILED 2 %0d",t);
 for(int i=0;i<4;i++) begin node n=new(i); n.nx=h; h=n; end if
    (h.len()!=4||h.nx.nx.v!=1||h.k!=3) $display("FAILED 3"); m["a"]=h; fork
    h.slow(3); m["a"].nx.slow(4); join if (h.v!=6||h.nx.v!=6||$time!=4)
    $display("FAILED 4"); if (!$cast(a,b)||a.s!=4) $display("FAILED 5");
    begin node c; c=new h; c.v=0; if (h.v!=6||c.nx!=h.nx)
    $display("FAILED 6"); end if (node::Y!=1) $display("FAILED 7");
    $display("PASSED"); end endmodule
