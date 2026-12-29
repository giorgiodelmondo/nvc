// Drivers of different strength
module strength2; wire a,b,c,d,e;
assign (strong1,weak0) a=1'b1; assign (weak1,strong0) a=1'b0;
assign (highz1,strong0) b=1'b1; assign (weak1,weak0) b=1'b0;
assign (strong1,highz0) c=1'b0; pullup(c);
assign (supply1,supply0) d=1; assign (strong1,strong0) d=0;
assign (pull1,pull0) e=1; assign (weak1,weak0) e=0;
initial begin #1 if (a!==1'bx||b!==0||c!==1||d!==1||e!==1)
   $display("FAILED %b",{a,b,c,d,e}); $display("PASSED"); end endmodule
