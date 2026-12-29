// $fmonitorh prints only when the value changes
module vmonitor1; reg [3:0] a; integer f,n,k; reg [8*20:1] l; initial begin
   f=$fopen("vmonitor1.txt","w"); $fmonitorh(f,"a=",a); a=1; #1 a=1; #1 a=12; #1
   a=12; #1 $fclose(f);
 f=$fopen("vmonitor1.txt","r"); k=0; while(!$feof(f)) begin n=$fgets(l,f);
    if(n>0) begin k=k+1; if (k==1&&l!=="a=1\n"||k==2&&l!=="a=c\n")
    $display("FAILED %0s",l); end end if (k!=2) $display("FAILED k %0d",k);
    $display("PASSED"); $finish; end endmodule
