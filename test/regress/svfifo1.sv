// Counter and queue compared with a reference model
module cnt #(int W=4)(input logic clk, rst_n, en, output logic [W-1:0] q,
   output logic tc); always_ff @(posedge clk or negedge rst_n) if(!rst_n)
   q<='0; else if(en) q<=q+1'b1; assign tc=&q; endmodule
module fifo #(int D=4,type T=logic [7:0])(input logic clk,rst,push,pop,input
   T d,output T q,output logic full,empty); T m[D]; logic [$clog2(D):0] w,r;
   assign empty=w==r; assign
   full=(w[$clog2(D)]!=r[$clog2(D)])&&(w[$clog2(D)-1:0]==r[$clog2(D)-1:0]);
   assign q=m[r[$clog2(D)-1:0]];
 always_ff @(posedge clk) if (rst) {w,r}<='0; else begin if (push&&!full)
    begin m[w[$clog2(D)-1:0]]<=d; w<=w+1; end if (pop&&!empty) r<=r+1; end
    endmodule
module svfifo1; typedef struct packed {logic [3:0] a; logic [3:0] b;} t_t;
   logic clk=0,rst=1,rn=0,en=0,push=0,pop=0,f,e,tc; logic [2:0] q; t_t d,o;
   t_t sb[$]; int err=0; always #5 clk=~clk; cnt #(3)
   c(.clk,.rst_n(rn),.en,.q,.tc); fifo #(.D(4),.T(t_t))
   ff(.clk,.rst,.push,.pop,.d,.q(o),.full(f),.empty(e));
 always @(posedge clk) if (!rst) begin if (pop&&!e) begin t_t x;
    x=sb.pop_front(); if (x!==o) err++; end if (push&&!f) sb.push_back(d);
    end
initial begin repeat(2) @(negedge clk); rst=0; rn=1; en=1; repeat(200) begin
   @(negedge clk); push=$urandom_range(1); pop=$urandom_range(1); d=$urandom;
   end push=1;pop=0; repeat(6) @(negedge clk); if(!f||sb.size!=4)
   $display("FAILED full"); push=0; pop=1; repeat(5) @(negedge clk);
   if(!e||sb.size!=0) $display("FAILED empty"); if (err)
   $display("FAILED err %0d",err); rn=0; #1 if (q!==0)
   $display("FAILED arst"); $display("PASSED"); $finish; end endmodule
