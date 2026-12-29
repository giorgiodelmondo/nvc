// Vectored and scalared nets
module netdecl1; wire vectored [7:0] a; wire scalared [7:0] b; tri1 scalared
   [3:0] c; reg [7:0] r;
assign a=r; assign b=~r; assign c=4'bz0z1;
initial begin r=8'h5a; #1 if (a!==8'h5a||b!==8'ha5||b[2]!==1||c!==4'b1011)
   $display("FAILED %h %h %b",a,b,c); $display("PASSED"); end endmodule
