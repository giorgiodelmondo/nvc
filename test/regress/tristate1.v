// Buses with several drivers, wired and pulled nets
module tristate1; reg [7:0] a; wire [7:0] b,c; reg oe1,oe2; reg [7:0] d1,d2;
   tri [7:0] bus; assign bus=oe1?d1:8'hzz; assign bus=oe2?d2:8'hzz; buf #1
   g[7:0](b,a); assign #2 c={a[3:0],a[7:4]}; wire [1:0] sl; assign
   sl[0]=a[0]; assign sl[1]=~a[0]; integer k,n; always @(bus) n=n+1; wand wa;
   assign wa=a[0]; assign wa=a[1]; wor wo; assign wo=a[0]; assign wo=a[1];
   supply0 z0; supply1 z1; tri0 t0; wire (pull1,pull0) dd=a[0]; assign
   dd=a[1];
initial begin n=0; oe1=1;oe2=0;d1=8'h11;d2=8'h91;a=8'ha5; #3 if
   (bus!==8'h11||b!==8'ha5||c!==8'h5a||sl!==2'b01) $display("FAILED 1");
   oe2=1; #1 if (bus!==8'bx001_0001) $display("FAILED 2 %b",bus); oe1=0; #1
   if (bus!==8'h91) $display("FAILED 3"); oe2=0; #1 if (bus!==8'hzz)
   $display("FAILED 4"); if (wa!==0||wo!==1||z0!==0||z1!==1||t0!==0||dd!==0)
   $display("FAILED 5 %b",{wa,wo,z0,z1,t0,dd}); if (n!=4)
   $display("FAILED 6 %0d",n); $display("PASSED"); end endmodule
