// Patterns, unions, enumerations and streaming
package p; typedef enum logic [2:0] {A,B=3,C} e_t; typedef struct packed {e_t
   e; logic [4:0] n;} s_t; typedef union packed {s_t s; logic [7:0] b; logic
   [1:0][3:0] h;} u_t; typedef struct {int i; string s; s_t q[2]; real r;}
   us_t; endpackage
module ustruct2; import p::*; s_t s; u_t u; us_t x,y; e_t e; logic [15:0] w;
   s_t [1:0] sa;
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y);
initial begin s='{C,5'h11}; `C(s,8'h91) `C(s.e.name=="C",1'b1)
   s='{n:1,default:0}; `C(s,1) s='{e:B,n:'1}; `C(s,8'h7f) u.b=8'ha5;
   `C(u.s.n,5) `C(u.h[1],4'ha) u.s.e=B; `C(u.b,8'h65) u.h[0]=0; `C(u,8'h60)
 x='{1,"abc",'{default:s},2.5}; y=x; `C(y.q[1],8'h7f) if
    (y.s!="abc"||y.r!=2.5) $display("FAILED s"); y.q[0].n=2;
    `C(x.q[0].n,5'h1f) `C(y.q[0],8'h62) if (x==y) $display("FAILED eq"); y=x;
    if (!(x==y)) $display("FAILED eq2");
 e=e_t'(4); `C(e.name=="C",1'b1) e=e.first; `C(e,0) e=e.next; `C(e,3)
    e=e.prev(1); `C(e,0) `C(e.num,3) if (e_t'(5) inside {A,B,C})
    $display("FAILED in"); if ($cast(e,7)) $display("FAILED cast");
    `C($cast(e,3),1)
 sa='{default:'{A,5'd3}}; `C(sa,16'h0303) sa[1].n=5'h1f; `C(sa,16'h1f03)
    {>>{w}}=sa; `C(w,16'h1f03) w={<<4{16'h1234}}; `C(w,16'h4321)
    w={<<{16'h8001}}; `C(w,16'h8001) w={<<byte{sa}}; `C(w,16'h031f)
    {<<4{sa}}=16'habcd; `C(sa,16'hdcba)
 $display("PASSED"); end endmodule
