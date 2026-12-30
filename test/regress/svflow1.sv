// Named arguments, loops, unique, priority and fork
module svflow1; int n,m;
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y);
function automatic int f(int a, int b=6, output int c, input int d=1); c=a+b;
   if (a==0) return -1; return b+d; endfunction
function void g(ref int x); x++; endfunction
function automatic int cnt(); static int k=10; k++; return k; endfunction
task automatic tk(input int d, inout int r); #d r=r+d; endtask
typedef int arr_t[3]; function automatic arr_t mk(int s); foreach(mk[i])
   mk[i]=s+i; endfunction
initial begin int c; `C(f(3,.c(c)),7) `C(c,9) `C(f(0,1,c),-1)
   `C(f(.d(5),.c(c),.a(1)),11) g(c); g(c); `C(c,9) void'(cnt()); `C(cnt(),12)
   n=1; fork tk(3,n); join `C(n,4) begin arr_t z; z=mk(4); `C(z[2],6) end
 for (int i=0,j=10;i<j;i++,j--) begin if (i==1) continue; if (i==4) break;
    m+=j; end `C(m,10+8+7) m=0; do begin m++; end while(m<5); `C(m,5)
    while(1) begin if (m--<0) break; end `C(m,-2)
 unique case (1'b1) (m>0):n=0; (m<0):n=1; endcase `C(n,1) priority if (n==0)
    n=5; else if (n==1) n=6; `C(n,6) case(n) inside [0:5]:n=1; 6,[8:9]:n=2;
    default:n=3; endcase `C(n,2) unique0 case(n) 7:n=1; endcase
 fork:fk begin #5 n=50; end begin #2 n=20; end join_any `C(n,20) disable
    fork; #10 `C(n,20) fork #3 n=33; join_none `C(n,20) wait fork; `C(n,33)
 for(int i=0;i<3;i++) fork automatic int k=i; begin #(k+1); m+=k; end
    join_none wait fork; `C(m,1) begin:bl static int st=4; st++; end
    repeat(2) begin automatic int z=3; z++; `C(z,4) end foreach_t();
    $display("PASSED"); end
task foreach_t; int a[1:0][1:2]; string s; foreach(a[i,j])
   s={s,$sformatf("%0d%0d ",i,j)}; if (s!="11 12 01 02 ")
   $display("FAILED fe %s",s); endtask
endmodule
