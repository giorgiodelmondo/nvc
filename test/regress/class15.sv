// Static and hidden members, copies and concurrent tasks
module class15; class C; static int n; int v; string s="i"; int q[$]; int
   aa[string]; function new; n++; v=n; endfunction function C dup; dup=new;
   dup.v=v; dup.q=q; return dup; endfunction virtual function void p(ref
   string o); o={o,s}; endfunction static function int cnt; return n;
   endfunction local int hid=3; function int geth(); return this.hid;
   endfunction endclass
class D extends C; int v; function new; super.new; v=100; s="d"; endfunction
   virtual function void p(ref string o); super.p(o); o={o,"!"}; endfunction
   function int sv; return super.v+v; endfunction endclass
 C c,k; D d; string o; C arr[4]; event ev; task automatic run(C x, int n);
    repeat(n) begin #1 x.v++; end endtask
initial begin c=new; d=new; k=d; o=""; k.p(o); if (o!="d!")
   $display("FAILED 1 %s",o); if (C::cnt()!=2||d.sv!=102||k.v!=2)
   $display("FAILED 2 %0d",d.sv); c.q.push_back(4); k=c.dup; k.q[0]=9; if
   (c.q[0]!=4||k.v!=1||k.geth!=3) $display("FAILED 3"); foreach(arr[i]) if
   (arr[i]!=null) $display("FAILED 4"); arr[2]=c; arr[2].aa["z"]=6; if
   (c.aa["z"]!=6) $display("FAILED 5"); fork run(c,3); run(c,2); join if
   (c.v!=6||$time!=3) $display("FAILED 6 %0d",c.v); if (!$cast(d,arr[2])) ;
   else $display("FAILED 7"); if (c==arr[2]&&c!=k&&c!=null) ; else
   $display("FAILED 8"); c=null; if (arr[2].v!=6) $display("FAILED 9");
   $display("PASSED"); end endmodule
