// Keys of all types and the methods of 1800-2023 section 7.9
module assoc1;
  typedef enum logic [1:0] {RED, GREEN, BLUE} col_t;
  typedef struct { int x; string s; } rec_t;
  int a[string];
  int b[int];
  logic [7:0] c[logic [99:0]];
  string w[*];
  int e[col_t];
  rec_t r[byte];
  int qa[string][$];
  int aa[int][string];
  string k; int i; col_t ck; logic [99:0] wk; byte bk;
  initial begin
    a["one"]=1; a["two"]=2; a["three"]=3;
    $display("%p %0d %0d", a, a.num(), a.size());
    foreach (a[s]) $display("%s=%0d", s, a[s]);
    $display("%0d %0d", a.exists("one"), a.exists("four"));
    if (a.first(k)) do $display("k=%s",k); while (a.next(k));
    if (a.last(k)) do $display("k=%s",k); while (a.prev(k));
    a.delete("two"); $display("%p",a);
    a["one"]++; a["zero"]++; a["one"] += 10; $display("%p",a);
    b[5]=1; b[-3]=2; b[0]=3; $display("%p", b);
    foreach (b[j]) $display("%0d:%0d", j, b[j]);
    c[100'h80000000000000000000]=8'hx1; c[3]=4; c['1]=7; $display("%p",c);
    foreach (c[z]) $display("%h", z);
    w[12]="a"; w[8'd3]="b"; w[80'h1]="c"; $display("%p",w);
    e[BLUE]=3; e[RED]=1; $display("%p",e);
    if (e.first(ck)) $display("%s", ck.name());
    r[-1].x = 4; r[-1].s="hey"; r[3]='{5,"yo"}; $display("%p",r);
    r[7].s = "z"; $display("%p", r[7]);
    qa["l"].push_back(3); qa["l"].push_back(4); qa["m"]='{9}; $display("%p", qa);
    aa[1]["x"]=1; aa[1]["y"]=2; aa[2]["z"]=3; $display("%p", aa);
    foreach (aa[p,q]) $display("%0d %s %0d", p, q, aa[p][q]);
    a = '{"q":1,"b":2,default:42}; $display("%p %0d", a, a["none"]);
    $display("%0d", b[77]);
    a.delete(); $display("%p %0d", a, a.size());
    b = '{3:30, 1:10, 2:20};
    $display("%0d %p %p", b.sum(), b.find with (item>10), b.find_index with (item>10));
    $display("%p %p", b.max(), b.unique_index());
    $display("%p", b.find with (item.index < 3));
  end
endmodule
