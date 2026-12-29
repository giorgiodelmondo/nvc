// Resistive and controlled bidirectional switches
module switch2; reg c; reg r; wire a,b,p,q; assign a=r; rtranif0(a,b,c);
   assign p=~r; tranif1 (p,q,c); pullup (weak1) (b);
initial begin r=0;c=0; #1 if (b!==0||q!==1'bz) $display("FAILED 1 %b%b",b,q);
   c=1; #1 if (b!==1||q!==1) $display("FAILED 2 %b%b",b,q); r=1; #1 if(q!==0)
   $display("FAILED 3"); $display("PASSED"); end endmodule
