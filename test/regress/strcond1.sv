// Conditional operator with string operands and an unknown condition
package P; reg [3:0] y[2]; reg [3:0] z[2]; endpackage
module strcond1; parameter string P1="abc"; parameter string E=""; 
  wire [3:0] x[2]; assign x = P::y; wire [3:0] x0 = P::y[0]; wire [3:0] w[2]; reg [3:0] ly[2]; assign w = ly;
  string a="aa", b="bb", r; reg c; integer ix; 
  initial begin
    $display("%h %h %h %h", P1['x], P1[ix], P1[3], E[0]); $display("00 00 00 00");
    c=1'bx; r = c ? a : b; $display("'%s' ''", r); b="aa"; r = c ? a : b; $display("'%s' 'aa'", r); r = c ? "zz" : "qq"; $display("'%s'",r);
    P::y[0]=1; P::y[1]=2; ly[0]=3; ly[1]=4; #1 $display("%0d %0d %0d 1 2 1, %0d %0d 3 4", x[0],x[1],x0,w[0],w[1]);
    P::y[1]=7; #1 $display("%0d 7", x[1]);
  end
endmodule
