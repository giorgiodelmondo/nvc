// Vectors of more than 64 bits
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y);
module wide11; logic [99:0] x,y; logic signed [99:0] s,t; logic [6:0] k;
   logic [199:0] w; int i; logic [64:0] c; logic signed [64:0] sc; bit [70:0]
   b2;
initial begin x=100'h123456789abcdef0123456789; y=~x;
 `C(x+y,'1)
 `C(x^y,{100{1'b1}})
 `C(x&y,100'h0)
 s=-100'sd12345678901234567890; t=100'sd987654321;
 `C(s/t,-100'sd12499999887)
 `C(s%t,-100'sd339506163)
 `C(s>>>60,-100'sd11)
 `C(s<t,1'b1)
 `C(x>y,1'b0)
 k=67; `C(x<<k>>k,x&33'h1_ffff_ffff)
 w={x,y}; `C(w[199-:100],x)
 `C(w[k+:33],y[99:67])
 c=65'h1_0000_0000_0000_0000; `C(c-1,65'h0_ffff_ffff_ffff_ffff)
 sc=-1; `C(sc,65'h1_ffff_ffff_ffff_ffff)
 `C(sc<0,1'b1)
 `C(sc*sc,65'd1)
 `C(65'(sc)>>1,65'h0_ffff_ffff_ffff_ffff)
 c[64]=1'bx; `C(c==0,1'bx)
 `C(|c,1'bx)
 c[0]=1; `C(|c,1'b1)
 `C($isunknown(c),1'b1)
 b2=c; `C(b2,71'h1)
 x[70:60]='z; `C(x[65],1'bz)
 `C(x+0,100'bx)
 `C($countones(100'(-1)),100)
 `C($signed(100'h8_00000000_00000000_00000000)<0,1'b1)
 `C(100'd3**50,100'd717897987691852588770249)
 for(i=0;i<100;i++) y[i]=i%3==0; `C(y[99:96],4'b1001)
 `C($clog2(100'h1<<80),80)
 $display("PASSED"); end endmodule
