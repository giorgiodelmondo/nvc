// Delays which are conditional expressions with 64 bits
module delay20; longint l = -10; logic signed [31:0] q=-5; wire a, b; reg c=0; localparam longint K=-7;
 assign #((longint'(-3 * 64'd1000) < 0) ? -longint'(-3 * 64'd1000) : 0) a = c; assign #((K<0)?-K:0) b=c;
 initial begin #100 c=1; #1 $display("%b%b 00",a,b); #10 $display("%b%b 01",a,b); #5000 $display("%b%b 11",a,b); end endmodule
