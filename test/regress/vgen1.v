// Nested loops and case in generate blocks
module leaf #(parameter N=1, parameter [7:0] V=N*3)(output [7:0] o); assign
   o=V+N; endmodule
module vgen1; genvar i,j; wire [7:0] o[0:5]; localparam L=clog(17);
function integer clog(input integer v); begin clog=0; v=v-1; while(v>0) begin
   clog=clog+1; v=v>>1; end end endfunction
generate for(i=0;i<2;i=i+1) begin:g for(j=0;j<3;j=j+1) begin:h if (j==1) leaf
   #(.V(8'd9)) u(o[i*3+j]); else leaf #(j+1) u(o[i*3+j]); end end endgenerate
generate case(L) 4: begin:c wire [3:0] w=4; end 5,6: begin:c wire [3:0] w=5;
   end default: begin:c wire [3:0] w=0; end endcase endgenerate
initial begin #1 if
   (o[0]!==4||o[1]!==10||o[2]!==12||o[5]!==12||c.w!==5||g[1].h[2].genblk1.u.N!==3)
   $display("FAILED %0d %0d %0d %0d",o[0],o[1],o[2],c.w); $display("PASSED");
   end endmodule
