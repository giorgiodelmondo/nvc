// Ports of kind inout with other widths and concatenations
module cp(inout [1:0] a, inout [1:0] b); assign a = b; endmodule
module cc(inout [3:0] p, input en); assign p = en ? 4'b0110 : 4'bz; wire [3:0] q = p; endmodule
module inout2; reg [2:0] r; wire i1; wire [1:0] i2; wire [2:0] i3; wire o1; wire [1:0] o2; wire [2:0] o3, o4;  wire x1; wire [1:0] x2; reg en=0, dx=1'bz; wire [1:0] n1;
 assign i1=r, i2=r, i3=r; cp c1(n1,i1); cp c2(o2,i3); cp c3(o1,i2); cp c4(o3,i2); cc c5({x1,x2}, en); assign x1 = dx;
 initial begin for (r=0;r<4;r=r+1) begin #1 $display("%b : %b=z%b  %b=%b %b=%b %b=z%b", r[1:0], n1, r[0], o2, r[1:0], o1, r[0], o3, r[1:0]); end
  en=1; #1 $display("%b %b 1 10", x1,x2); en=0; dx=1; #1 $display("%b %b %b z1zz", x1,x2,c5.q); end
endmodule
