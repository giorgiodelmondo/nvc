// let, $unit, type operator and final
typedef logic [7:0] b_t; const int GC=5; int gv=3; function automatic int
   gf(int x); return x+gv; endfunction
module svmisc1; let mx(a,b)=(a>b)?a:b; b_t x; wire [3:0] w; tri logic [1:0]
   tt; int n; var int vi;
initial begin x=mx(3,7); if (x!=7||gf(1)!=4||$unit::GC!=5)
   $display("FAILED 1"); svmisc1.n=4; if (n!=4||svmisc1.n!=4)
   $display("FAILED 2"); if ($typename(x)=="") $display("FAILED 3"); begin
   typedef int l_t; l_t q; q=type(n)'(4.4); if (q!=4) $display("FAILED 4");
   end n=$bits(b_t)+$bits(x[3:0])+$bits({x,n}); if (n!=52)
   $display("FAILED 5 %0d",n); if (type(x)!=type(b_t)) $display("FAILED 6");
   $display("PASSED"); end final if (n!=52) $display("FAILED 7"); endmodule
