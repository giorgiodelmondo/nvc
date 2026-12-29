// Methods of strings
module string6; string s,t; int i; byte b; real r; logic [23:0] v;
`define C(x,y) if ((x)!=(y)) $display("FAILED line %0d",`__LINE__);
initial begin s="Hello"; `C(s.len,5) `C(s.toupper,"HELLO")
   `C(s.tolower,"hello") `C(s.substr(1,3),"ell") `C(s.substr(3,9),"")
   `C(s.getc(1),"e") `C(s[0],"H") s.putc(0,"J"); `C(s,"Jello") s[4]="y";
   `C(s,"Jelly") `C(s.compare("Jelly"),0) `C(s.icompare("JELLY"),0) if
   (!(s<"Kelly")||s=="") $display("FAILED cmp");
 t={s," ",s}; `C(t.len,11) t={3{"ab"}}; `C(t,"ababab") t="123";
    `C(t.atoi,123) t="ff"; `C(t.atohex,255) t="17"; `C(t.atooct,15) t="101";
    `C(t.atobin,5) t="2.5"; `C(t.atoreal,2.5) t.itoa(-42); `C(t,"-42")
    t.hextoa(255); `C(t,"ff") t.bintoa(5); `C(t,"101") t.octtoa(8);
    `C(t,"10") t.realtoa(1.5); `C(t,"1.5")
 v="abc"; t=string'(v); `C(t,"abc") $sformat(t,"%s-%0d-%p",s,3,8'h4);
    `C(t,"Jelly-3-4") t=$sformatf("%05.1f|%x|%0t",2.25,8'hA,5);
    `C(t,"002.2|0a|5") t=""; `C(t.len,0) t={t,"x"}; `C(t,"x")
    s="a\tb\x41\101"; `C(s.len,5) `C(s[3],8'h41) `C(s[4],8'h41)
 case(t) "y":i=1; "x":i=2; endcase `C(i,2) begin string q[$]={"b","a"};
    q.sort; `C(q[0],"a") end if (t inside {"w","x"}) i=3; `C(i,3)
    `C($sscanf("ab 5","%s %d",t,i),2) `C(t,"ab") `C(i,5) $display("PASSED");
    end endmodule
