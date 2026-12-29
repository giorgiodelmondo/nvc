// Parts of memories in files and arithmetic with 128 bits
module readmem2; reg [7:0] mem[0:7], mm[7:0]; integer i; reg [1:0] st; reg
   [7:0] t[0:1][0:2]; reg [63:0] big; reg [127:0] h; wire [7:0] ww[0:1];
   assign ww[0]=mem[1]; assign ww[1]=ww[0]+1;
initial begin for(i=0;i<8;i=i+1) mem[i]=i; $writememh("readmem2.hex",mem);
   $readmemh("readmem2.hex",mm); if (mm[0]!==0||mm[7]!==7)
   $display("FAILED 1 %h",mm[0]); $writememb("readmem2.bin",mem,2,3);
   for(i=0;i<8;i=i+1) mm[i]=8'hee; $readmemb("readmem2.bin",mm,4,5); if
   (mm[4]!==2||mm[5]!==3||mm[6]!==8'hee)
   $display("FAILED 2 %h %h",mm[4],mm[6]);
 t[1][2]=8'h77; t[0][2]=1; if (t[1][2][6:4]!==7||t[0][2]!==1)
    $display("FAILED 3"); #1 if (ww[1]!==2) $display("FAILED 4 %h",ww[1]);
    big=64'hffff_ffff_ffff_ffff; big=big+1; if (big!==0)
    $display("FAILED 5"); h=128'h1<<100; if (h[100]!==1||(h>>99)!==2)
    $display("FAILED 6"); h=~128'h0; h=h*h; if (h!==1)
    $display("FAILED 7 %h",h); h=128'd1000000007*128'd998244353; if
    (h%128'd998244353!==0||h/128'd1000000007!==998244353)
    $display("FAILED 8"); $display("PASSED"); end endmodule
