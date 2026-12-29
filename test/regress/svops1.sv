// Operators added by SystemVerilog
module svops1; logic [7:0] a,b; int i; bit [3:0] n; logic signed [7:0] s;
   byte y; longint l; shortint h;
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y);
initial begin a=10; a+=5; a-=1; a*=2; `C(a,28) a/=3; `C(a,9) a%=4; `C(a,1)
   a<<=3; a|=1; a^=3; `C(a,10) a&=8'h0e; a>>=1; `C(a,5) s=-8; s>>>=2;
   `C(s,-8'sd2) s<<<=1; `C(s,-8'sd4)
 i=5; a=i++ + 1; `C(a,6) `C(i,6) a=--i; `C(a,5) `C(5 inside {[1:4],7},1'b0)
    `C(5 inside {[1:$]},1'b1) `C(4'b1x00 ==? 4'b1?00,1'b1) `C(4'b1010 ==?
    4'b1??1,1'b0) `C(4'b1000 !=? 4'b1???,1'b0)
 `C(16'(8'shff),16'hffff) `C(4'(8'hab),4'hb) `C(signed'(4'hf)<0,1'b1)
    `C(unsigned'(-1)>0,1'b1) `C(int'(2.6),3) `C($bits(3'(1)),3) y=200;
    `C(y,-56) l=40'h1_0000_0000*2; `C(l,64'h2_0000_0000) h=16'h8000;
    `C(int'(h),-32768)
 n='1; `C(n,15) n=4'bx1; `C(n,1) a='x; `C(a,8'hxx) a='z; `C(a==='z,1'b1)
    `C({4{a[0]}},4'bzzzz) i=3; `C((i==3) ? "ab" : "cd","ab")
    `C($countones(8'hf1),5) `C($onehot(8'h10),1'b1) `C($onehot0(8'h11),1'b0)
    `C($clog2(33),6) `C($clog2(0),0) `C($clog2(1),0)
 `C($countbits(8'b1x0z1x00,'x,'z),3) `C(2**3**2,64) `C(1'b1 ? 8'sh80 : 4'd0,
    8'h80) `C(-8'sd128/-8'sd1,-8'sd128) `C((a=3)+1,8'd4) `C(a,3) if (1.0
    inside {0.5,1.0}) i=9; `C(i,9) `C(64'd5-64'd7,-64'sd2)
 begin automatic int unsigned u=32'hffffffff; `C(u+1>0,1'b0)
    `C(u+64'd1>0,1'b1) `C(u/2,32'h7fffffff) `C(u>-1,1'b0) end `C(8'd255+8'd1
    == 9'd256,1'b1) `C(3'sb100*1,-4)
 $display("PASSED"); end endmodule
