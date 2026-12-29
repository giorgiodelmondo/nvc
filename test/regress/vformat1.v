// Format specifiers with widths and unknown digits
module vformat1; reg [11:0] v; reg [8*20:1] s; integer i; real r; reg [3:0] x;
task ck(input [8*20:1] a, input [8*20:1] b); if (a!==b)
   $display("FAILED [%0s] want [%0s]",a,b); endtask
initial begin v=12'h0a5; x=4'b1x0z;
 $sformat(s,"%d|%0d|%5d",v,v,v); ck(s," 165|165|  165");
 $sformat(s,"%h|%0h|%o|%b",v,v,v,4'd5); ck(s,"0a5|a5|0245|0101");
 $sformat(s,"%h|%o|%d|%b",x,x,x,x); ck(s,"X|1X| X|1x0z");
 $sformat(s,"%h %d",4'bzzzz,4'bzzzz); ck(s,"z  z");
 $sformat(s,"%h %d",4'bxxxx,8'bx); ck(s,"x   x");
 $sformat(s,"%c%c%%",8'h41,8'h42); ck(s,"AB%");
 i=-5; $sformat(s,"%0d|%4d|%h",i,i,i); ck(s,"-5|  -5|fffffffb");
 r=1.5; $sformat(s,"%f|%0.2f|%6.1f",r,r,r); ck(s,"1.500000|1.50|   1.5");
 $sformat(s,"%e|%g",r,r); ck(s,"1.500000e+00|1.5");
 $sformat(s,"%s|%5s|%-5s|","ab","ab","ab"); ck(s,"ab|   ab|ab   |");
 $sformat(s,"%-6d|%06d|",12,12); ck(s,"12    |000012|");
 $swriteo(s,12'o1234); ck(s,"1234"); $swriteb(s,3'b01x); ck(s,"01x");
    $swriteh(s,8'hcd); ck(s,"cd");

 $display("PASSED"); end endmodule
