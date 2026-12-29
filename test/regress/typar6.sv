// Type, string and unsized parameters
package pk; parameter int W=4; localparam logic [W-1:0] K='{0:1,default:0};
   function automatic int sq(int x); return x*x; endfunction typedef logic
   [W-1:0] w_t; endpackage
module m #(parameter type T=int, parameter T INIT=T'(3), int N=pk::sq(3),
   string S="def", parameter logic [N-1:0] MASK='1, localparam int
   M=N*2)(output T o, input pk::w_t i); assign o=INIT+i; endmodule
module typar6; pk::w_t i=2; int o; byte b; logic [2:0] c; m a(.o,.i); m
   #(.T(byte),.INIT(8'd100),.S("xy"),.N(3)) q(b,i); m #(logic [2:0],7)
   r(.*,.o(c));
localparam int TAB[4]='{1,2,4,8}; localparam P=TAB[2]+pk::sq(2); if (P==8)
   begin:ok wire t=1; end else $error("no"); $info("elab");
initial begin #1 if
   (o!=5||b!=102||c!==1||a.N!=9||a.M!=18||q.S!="xy"||q.MASK!==3'b111||pk::K!==4'b0001||ok.t!==1)
   $display("FAILED %0d %0d %0d %0d",o,b,c,a.M); $display("PASSED"); end
   endmodule
