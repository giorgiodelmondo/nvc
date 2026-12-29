// Radix variants of $fdisplay and $fwrite, $fscanf and $sscanf
module fileio2; integer f,c,n,a; reg [7:0] b; reg [8*12:1] l; integer m;
initial begin f=$fopen("fileio2.txt","w"); $fdisplayb(f,4'd5);
   $fdisplayo(f,6'o17); $fwriteb(f,2'b10); $fwriteo(f,3'd7);
   $fwriteh(f,8'hab); $fdisplay(f); $fstrobeh(f,8'h3c); #1 $fclose(f);
 f=$fopen("fileio2.txt","r"); n=$fgets(l,f); if (n!=5||l!=="0101\n")
    $display("FAILED 1 %0d %0s",n,l);
 n=$fscanf(f,"%o",a); if (n!=1||a!=15) $display("FAILED 2 %0d",a);
    c=$fgetc(f); n=$fgets(l,f); if (l!=="107ab\n")
    $display("FAILED 3 %0s",l);
 n=$fscanf(f,"%h",a); if (a!='h3c) $display("FAILED 4 %h",a); c=$fgetc(f);
    c=$fgetc(f); if (c!=-1||!$feof(f)) $display("FAILED 5 %0d",c);
    $fclose(f);
 n=$sscanf("12 ab 1x0 3.5 zz","%d %h %b",a,b,l); if
    (n!=3||a!=12||b!=8'hab||l[3:1]!==3'b1x0) $display("FAILED 6 %0d",n);
 n=$sscanf("k=7,q","k=%d,%c",a,b); if (n!=2||a!=7||b!="q")
    $display("FAILED 7"); n=$sscanf("5 6","%*d %d",a); if (n!=1||a!=6)
    $display("FAILED 8 %0d %0d",n,a);
 $display("PASSED"); end endmodule
