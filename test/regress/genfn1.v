// Generate conditions which use a function declared later
module genfn1; localparam L=cl(17); localparam [L:0] V=cl(9); wire
   [cl(17)-1:0] w; wire [L-1:0] x;
genvar i; generate if (L==5) begin:c wire k=1; end else begin:c wire k=0; end
   for (i=0;i<L;i=i+1) begin:q wire z=1; end if (cl(17)==5) begin:e wire k=1;
   end else begin:e wire k=0; end endgenerate
function integer cl(input integer v); begin cl=0; v=v-1; while(v>0) begin
   cl=cl+1; v=v>>1; end end endfunction
sb #(cl(33)) s(); initial begin #1 if
   ($bits(w)!=5||$bits(x)!=5||$bits(V)!=6||V!==4)
   $display("FAILED 1 %0d %0d %0d",$bits(w),$bits(x),V); if
   (c.k!==1||e.k!==1||s.N!=6) $display("FAILED 2 %b %b %0d",c.k,e.k,s.N); if
   (q[4].z!==1) $display("FAILED 3"); $display("PASSED"); end endmodule
module sb; parameter N=1; endmodule
