// Methods of arrays, queues and associative arrays
module arrquery2; int a[4]='{4,1,3,2}; int q[$]; int d[]; logic [3:0][7:0]
   pk; byte m[2][3]; int aa[string]; int s;
`define C(x,y) if ((x)!==(y)) $display("FAILED line %0d %h %h",`__LINE__,x,y);
initial begin a.sort; `C(a[0],1) `C(a[3],4) a.reverse; `C(a[0],4) a.rsort
   with (item%3); `C(a[0]%3,2) `C(a.sum,10) `C(a.product,24)
 `C(a.sum with (item*2),20) `C(a.xor,4) q=a.find with (item>2); `C(q.size,2)
    q=a.find_index with (item==4); `C(q.size,1) q=a.min; `C(q[0],1) q=a.max;
    `C(q[0],4)
 q='{1,2,2,3,3,3}; q=q.unique; `C(q.size,3) q=q.find_first with (item>1);
    `C(q[0],2) q={1,2,3,4}; q=q[1:2]; `C(q.size,2) q={q,9,q}; `C(q.size,5)
    `C(q[$],3) `C(q[$-2],9) q.delete(0); q.insert(1,7); `C(q[1],7)
    `C(q.pop_front,3) `C(q.pop_back,3)
 q=a.find_last with (item<3); q=a.find_last_index(x) with (x>0); `C(q[0],3)
    q=a.find_first_index with (item.index==2); `C(q[0],2)
 d=new[3]; foreach(d[i]) d[i]=i*i; d=new[5](d); `C(d[2],4) `C(d[4],0)
    `C(d.size,5) d={d,1,2}; `C(d.size,7) `C(d.and,0) `C(d.or,7)
 pk=32'h11223344; `C(pk[1],8'h33) pk[3][7:4]=9; `C(pk,32'h91223344)
    foreach(m[i,j]) m[i][j]=i*3+j; s=0; foreach(m[i,j]) s+=m[i][j]; `C(s,15)
 aa["x"]=1; aa["b"]=2; `C(aa.num,2) `C(aa.exists("q"),0) begin string k;
    void'(aa.first(k)); if (k!="b") $display("FAILED k"); void'(aa.next(k));
    if (k!="x") $display("FAILED k2"); `C(aa.next(k),0) end aa.delete("x");
    `C(aa.size,1) aa='{"p":5,default:9}; `C(aa["zz"],9) `C(aa["p"],5)
 `C($size(m),2) `C($size(m,2),3) `C($dimensions(m),3)
    `C($unpacked_dimensions(m),2) `C($high(pk),3) `C($left(pk,2),7)
    `C($increment(a),-1)
 $display("PASSED"); end endmodule
