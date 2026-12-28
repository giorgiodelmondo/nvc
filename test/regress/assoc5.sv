// Implicit sensitivity and continuous assignments
module assoc5; int q[$]; int m[string]; int n,k,e,f; string s="a"; logic [7:0] mm[byte]; wire [7:0] w; wire [31:0] tw;
 always_comb begin n=0; foreach(m[i]) n++; end
 always_comb begin k=0; foreach(q[i]) k++; end
 always @* e = m.exists(s);
 always_comb f = m.sum();
 assign w = mm[3]; assign tw = mm.num();
 initial begin mm[3]=0; m["a"]=1; m["b"]=2; q.push_back(1); #1 $display("%0d %0d %0d %0d %0d %0d",n,k,e,f,w,tw);
  s="z"; #1 $display(e); m["z"]=0; #1 $display(e,f); m.delete(); mm[3]=9; mm[4]=1; #1 $display(n,e,f,w,tw); end
endmodule
