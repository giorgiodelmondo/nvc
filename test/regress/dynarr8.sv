// Nested dynamic arrays and queues in structures
module dynarr8; logic [7:0] a[4]; logic [3:0][7:0] p; struct packed {logic
   [3:0] h,l;} s; int i=1; int q[$][2]; int dd[][]; int as[int][$]; typedef
   struct {int k; int q[$];} st; st z; string sa[2]='{"a","b"};
initial begin a='{default:0}; a[i][i+:2]=2'b11; if (a[1]!==6)
   $display("FAILED 1"); a[1:2]='{8'h1,8'h2}; if(a[2]!==2)
   $display("FAILED 2"); p=32'(a[1])<<8; if (p[1]!==1) $display("FAILED 3");
   p[2:1]=16'hbeef; if (p!==32'h00beef00) $display("FAILED 4 %h",p); s=8'h12;
   s.h++; s.l+=3; if (s!==8'h25) $display("FAILED 5");
 dd=new[2]; foreach(dd[i]) dd[i]=new[i+1]; dd[1][1]=5; if
    (dd[1].size!=2||dd[1][1]!=5) $display("FAILED 6"); as[3].push_back(4);
    as[3].push_back(6); if (as[3].size!=2||as[3][1]!=6||as.num!=1)
    $display("FAILED 7"); z.q.push_back(8); z.k=z.q[0]; if (z.k!=8)
    $display("FAILED 8"); if ({sa[0],sa[1]}!="ab") $display("FAILED 9");
    $display("PASSED"); end endmodule
