// Assignments to concatenations, selects and memories
module lvalue1; reg [3:0] a,b; reg c; reg [7:0] m[0:3]; integer i; wire [3:0]
   wa; wire wb; assign {wb,wa}=5'b10110; reg [0:7] up; reg [7:0] dn;
initial begin {c,a,b}=9'h1a5; if ({c,a,b}!==9'h1a5) $display("FAILED 1");
   {a,b}<={b,a}; #1 if (a!==5||b!==4'ha) $display("FAILED 2"); if
   (wb!==1||wa!==6) $display("FAILED 3");
 for(i=0;i<4;i=i+1) m[i]=i*17; m[2][3:0]=4'h9; m[3][7]=1; if
    (m[2]!==8'h29||m[3]!==8'hb3) $display("FAILED 4 %h %h",m[2],m[3]);
    m[1'bx]=0; if(m[0]!==0||m[1]!==17) $display("FAILED 5"); if (m[7]!==8'bx)
    $display("FAILED 6");
 up=8'h81; up[0:3]=4'h3; if (up!==8'h31||up[2]!==1||up[7]!==1)
    $display("FAILED 7"); up[2+:3]=3'b000; if(up!==8'h01)
    $display("FAILED 8 %h",up); dn=0; i=1; dn[i*2+:2]=3; dn[7-:1]=1; if
    (dn!==8'h8c) $display("FAILED 9"); dn[9]=1; dn[-1+:3]=3'b111; if
    (dn!==8'h8f) $display("FAILED 10 %h",dn);
 $display("PASSED"); end endmodule
