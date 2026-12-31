// Names and subroutines of the enclosing instances which differ for
// every instance of a module
module sib; reg [7:0] x; task get(output [7:0] r); r = x+1; endtask endmodule
module child(output reg [7:0] a, b, c, d); initial begin #1 a = u_s.x; u_s.get(b); set(c); d = fn(3); #1 u_s.x = a + 100; end endmodule
module pa(output [7:0] a,b,c,d,output [7:0] e); sib u_s(); initial u_s.x = 1; assign e = u_s.x; task set(output [7:0] r); r = 8'ha1; endtask function [7:0] fn(input [7:0] i); fn = i+10; endfunction child u(a,b,c,d); endmodule
module pb(output [7:0] a,b,c,d,output [7:0] e); sib u_s(); initial u_s.x = 2; assign e = u_s.x; task set(output [7:0] r); r = 8'hb2; endtask function [7:0] fn(input [7:0] i); fn = i+20; endfunction child u(a,b,c,d); endmodule
module upcall1; wire [7:0] a1,b1,c1,d1,e1,a2,b2,c2,d2,e2; pa p1(a1,b1,c1,d1,e1); pb p2(a2,b2,c2,d2,e2);
 initial begin #5 $display("%h %h %h %h %h (01 02 a1 0d 65)", a1,b1,c1,d1,e1);  $display("%h %h %h %h %h (02 03 b2 17 66)", a2,b2,c2,d2,e2); end endmodule
