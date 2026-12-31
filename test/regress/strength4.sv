// Three-state gates and switches with an unknown control
module strength4; reg d,c,d2,c2; wire y; wire [1:0] z; wire a,b; reg ra,rb;
 bufif1 (pull0,pull1) (y,d,c); bufif1 (strong0,strong1) (y,d2,c2);
 notif0 g[1:0] (z, {d,d2}, {c,c2});
 assign (strong0,strong1) a = ra; assign (weak0,weak1) b = rb; tranif1 (a,b,c);
 initial begin {d,c,d2,c2}=4'b0x00; ra=0; rb=0; #1 $display("%b %v PuL", y,y); {d,c}=2'b1x; #1 $display("%b %v PuH",y,y);
  {d,c,d2,c2}=4'b010x; #1 $display("%b %v 0",y,y);  {d,c,d2,c2}=4'bx10x; #1 $display("%b %v 65X",y,y); {d,c,d2,c2}=4'b110x; #1 $display("%b %v x",y,y);
  {d,c,d2,c2}=4'b0x1x; #1 $display("%b %v %v StH StL",z,z[1],z[0]);
  c=1'bx; ra=0; rb=0; #1 $display("%v %v St0 St0/We0", a,b); ra=0; rb=1; #1 $display("%v %v St0 x", a,b); rb=1'bz; #1 $display("%v %v St0 StL", a,b); end
endmodule
