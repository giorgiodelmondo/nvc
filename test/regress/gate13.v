// All kinds of gates with unknown and high impedance inputs
module gate13; reg a,b,g; wire x1,x2,n0,n1,b0,b1,rc,rn,rp,t; wire o1,o2;
xnor(x1,a,b); xnor #1 (x2,a,b,g); notif0(n0,a,g); notif1(n1,a,g);
   bufif0(b0,a,g); bufif1(b1,a,g);
rcmos(rc,a,g,~g); rnmos(rn,a,g); rpmos(rp,a,g); not(o1,o2,a);
initial begin a=1;b=0;g=1; #2
 if
    (x1!==0||x2!==1||n0!==1'bz||n1!==0||b0!==1'bz||b1!==1||rc!==1||rn!==1||rp!==1'bz||o1!==0||o2!==0)
    $display("FAILED 1 %b",{x1,x2,n0,n1,b0,b1,rc,rn,rp,o1,o2});
 g=0; #2 if
    (x2!==0||n0!==0||n1!==1'bz||b0!==1||b1!==1'bz||rc!==1'bz||rn!==1'bz||rp!==1)
    $display("FAILED 2 %b",{x2,n0,n1,b0,b1,rc,rn,rp});
 a=1'bx;b=1;#2 if (x1!==1'bx) $display("FAILED 3");
 a=1'bz; g=0; #2 if (b0!==1'bx) $display("FAILED 4 %b",b0);
    $display("PASSED"); end endmodule
