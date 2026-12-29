// Queues of structures, sorting and streaming
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y);
module queue11; string s; int i; byte q[$]; logic [31:0] w; bit b[]; int d[];
   typedef struct {int a; string n;} st; st sq[$]; st x; int m[int]; int
   r[$]; string ks; int qq[$][$];
initial begin s="hello"; foreach(s[k]) q.push_back(s[k]); `C(q.size,5)
   `C(q[4],8'h6f) {>>{w}}={8'd1,8'd2,8'd3,8'd4}; `C(w,32'h01020304)
 for(int k=0;k<4;k++) begin x.a=3-k; x.n=$sformatf("n%0d",k);
    sq.push_back(x); end sq.sort with (item.a); `C(sq[0].n=="n3",1'b1)
    r=sq.find_index with (item.a>1); `C(r.size,2) `C(sq.sum with (item.a),6)
    sq.delete(1); `C(sq.size,3) sq.insert(0,'{9,"z"}); `C(sq[0].a,9)
 m[5]=50; m[-3]=30; m[10]=1; void'(m.first(i)); `C(i,-3) void'(m.last(i));
    `C(i,10) void'(m.prev(i)); `C(i,5) i=0; foreach(m[k]) i+=k; `C(i,12) if
    (m.exists(7)||m[7]!=0||m.num!=3) $display("FAILED e"); m.delete;
    `C(m.num,0)
 qq.push_back('{1,2}); qq.push_back('{3}); qq[1].push_back(4);
    `C(qq[1].size,2) `C(qq[1][1],4) d='{5,3,1}; d.sort; `C(d[0],1) r=d;
    r.push_front(0); `C(r[3],5) r=r[1:$]; `C(r.size,3) r={}; `C(r.size,0)
    `C(r.sum,0) d=new[2]('{7,8,9}); `C(d.size,2) `C(d[1],8) d.delete;
    `C(d.size,0) r='{3,1,2}; r.shuffle; `C(r.sum,6) r.reverse; r.sort;
    `C(r[0],1) `C(r[2],3)
 $display("PASSED"); end endmodule
