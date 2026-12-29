// Conversions of integers of 64 bits and more, $clog2
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y);
module real23; real r; logic [99:0] x; logic signed [99:0] s; logic [63:0] u;
   bit [63:0] bu; bit [89:0] bx; time t; logic [127:0] h; parameter real
   P=100'h1<<90; localparam [99:0] Q=1e25; int k;
initial begin
 u='1; r=u; `C(r==18446744073709551616.0,1'b1)
 bu=64'h8000_0000_0000_0401; r=bu; `C($realtobits(r),64'h43e0000000000001)
 bu=64'h8000_0000_0000_0400; r=bu; `C($realtobits(r),64'h43e0000000000000)
 h=128'h1_0000_0000_0000_0800_0000_0000_0000_00;
    h=(128'd1<<100)|(128'd1<<47)|1; r=h;
    `C($realtobits(r),64'h4630000000000001)
 h=(128'd1<<100)|(128'd1<<47); r=h; `C($realtobits(r),64'h4630000000000000)
 x=5; r=x; `C(r==5.0,1'b1)
 bx=77; r=bx; `C(r==77.0,1'b1)
 s=-5; r=s; `C(r==-5.0,1'b1)
 s=-(100'sd1<<<70); r=s; `C(r== -(2.0**70),1'b1)
 `C(s*0.5== -(2.0**69),1'b1)
 `C(s<0.0,1'b1)
 `C(P==2.0**90,1'b1)
 `C(Q,100'd10000000000000000905969664)
 x=2.0**80; `C(x,100'h1<<80)
 s=-(2.0**80); `C(s,-(100'sd1<<<80))
 s=-2.5; `C(s,-100'sd3)
 s=2.5; `C(s,100'sd3)
 s=-(2.0**64); `C(s,100'hfffffffff0000000000000000)
 u=1.5e19; `C(u,64'd15000000000000000000)
 u=-1.0; `C(u,64'hffff_ffff_ffff_ffff)
 bu=0.4; `C(bu,64'd0)
 bu=0.5; `C(bu,64'd1)
 t=3.6; `C(t,64'd4)
 x='0; r=x; `C(r==0.0,1'b1)
 x=100'bx01; r=x; `C(r==1.0,1'b1)
 `C($itor(64'hffff_ffff_ffff_ffff)>0.0,1'b1)
 `C($clog2(100'h1<<80),80)
 `C($clog2((100'h1<<80)+1),81)
 `C($clog2(33'h1_0000_0000),32)
 `C($clog2(32'h8000_0001),32)
 `C($clog2(0),0)
 `C($clog2(1),0)
 `C($clog2(2),1)
 `C($clog2(3),2)
 k=$bits(logic [$clog2(64'h1_0000_0000)-1:0]); `C(k,32)
 $display("PASSED"); end endmodule
