// Width, sign and unknown bits of expressions
module vexpr1; reg signed [7:0] a; reg [7:0] b; reg [3:0] c; reg [15:0] w;
   integer i; reg signed [3:0] n;
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y)
initial begin a=-8'sd7; b=8'd200; c=4'hf; n=-3;
 w=b+8'd100; `C(w,16'd300); w={b+8'd100}; `C(w,16'd44); w=a; `C(w,16'hfff9);
    w=a+b; `C(w,16'd449); w=a>>>1; `C(w,16'hfffc); w=a>>1; `C(w,16'h7ffc);
 `C(a/2,-3); `C(a%3,-1); `C(-7/2,-3); `C(-7%-3,-1); `C(7%-3,1);
    w=(c+4'd1)>>1; `C(w,16'd8);
 `C($signed(c)>>>1,4'shf); `C(n*n,4'd9); w=n*n; `C(w,16'd9); `C(&c,1'b1);
    `C(~^4'b0111,1'b0); `C(^4'b01x0,1'bx); `C(|4'b01x0,1'b1);
    `C(&4'b01x0,1'b0);
 `C(4'b1x01==4'b0x01,1'b0); `C(4'b1x01==4'b1x01,1'bx);
    `C(4'b1x01===4'b1x01,1'b1); `C(1'bx&&1'b0,1'b0); `C(1'bx||1'b1,1'b1);
    `C(!4'b0x00,1'bx);
 `C(1'bx ?4'b1010:4'b1001,4'b10xx); `C(a<b,1'b0); `C(a<$signed(b),1'b0);
    `C(-1<0,1'b1); `C(-1<1'b0,1'b0); `C(2**10,1024); `C(2**-1,0);
    `C((-1)**-3,-1); `C(3'd2**2,3'd4);
 `C({2{3'b101}},6'b101101); `C({1'b1,{2{2'b01}}},5'b10101); `C(b[7-:4],4'hc);
    `C(b[3+:2],2'b01); i=9; `C(b[i],1'bx); i=2; `C(b[i+:4],4'h2);
    `C(b[6+:4],4'bxx11);
 `C(5/0,32'bx); `C(8'h80>>4'bx,8'bx); `C(16'hffff*16'hffff,16'h0001);
    `C(4'd12+4'd7,4'd3); `C(-4'd1,4'd15); `C(~1'b0+1'b1,1'b0);
    `C("ab"<"b",1'b0); `C(8'sb1000_0000 >>> 9,8'shff);
 $display("PASSED"); end endmodule
