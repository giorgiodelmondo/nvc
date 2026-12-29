// Order of assignments and memories in always_comb
module always12; logic clk=0; logic [7:0] a=0,b=0,c=0; int n=0; always #5
   clk=~clk; always_ff @(posedge clk) begin a<=a+1; b<=a; end always_ff
   @(posedge clk) c<=b; logic y; logic [1:0] s=0; always_comb begin y=0;
   unique case(s) 0:y=1; 1:y=0; default:y=1; endcase end
 logic [3:0] g; always_comb for(int i=0;i<4;i++) g[i]=a[3-i]; logic [7:0]
    mem[4]; logic [1:0] ad=0; wire [7:0] rd=mem[ad]; always_comb if (ad==1)
    n=mem[1]; else n=0;
initial begin foreach(mem[i]) mem[i]=i+10; #1 if (rd!==10)
   $display("FAILED 1"); mem[0]=33; #1 if (rd!==33) $display("FAILED 2");
   ad=1; #1 if (n!=11) $display("FAILED 3"); mem[1]=44; #1 if (n!=44)
   $display("FAILED 4 %0d",n); repeat(3) @(posedge clk); #1 if
   (a!==3||b!==2||c!==1) $display("FAILED 5"); if (g!==4'b1100)
   $display("FAILED 6 %b",g); s=1; #0 #0 if (y!==0) $display("FAILED 7");
   $display("PASSED"); $finish; end endmodule
