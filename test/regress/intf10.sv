// Arrays of interfaces with tasks, functions and modports
interface bus #(parameter W=8)(input logic clk); logic [W-1:0] d; logic v;
   function automatic logic par(); return ^d; endfunction task send(input
   logic [W-1:0] x); @(posedge clk); d<=x; v<=1; @(posedge clk) v<=0; endtask
 modport m(output d,v, input clk, import send); modport s(input d,v,clk,
    import par); clocking cb @(posedge clk); input d,v; endclocking
    endinterface
module mst(bus.m b); initial begin b.v=0; b.d=0; b.send(8'h31);
   b.send(8'h42); end endmodule
module slv(bus.s b, output int n, output logic [7:0] l, output logic p);
   initial n=0; always_ff @(posedge b.clk) if (b.v) begin n<=n+1; l<=b.d;
   p<=b.par(); end endmodule
module intf10; logic clk=0; always #5 clk=~clk; bus #(8) b[2](clk); int n[2];
   logic [7:0] l[2]; logic p[2]; genvar g; generate for(g=0;g<2;g++) begin:q
   mst m(b[g]); slv s(b[g],n[g],l[g],p[g]); end endgenerate
initial begin #100 if (n[0]!=2||n[1]!=2||l[1]!==8'h42||p[0]!==0)
   $display("FAILED %0d %h",n[0],l[1]); $display("PASSED"); $finish; end
   endmodule
