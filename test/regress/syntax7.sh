set -e

# The messages for these pieces of Verilog, one per line, and the exit status
# when they are analysed, elaborated and run

cat > c.txt <<'EOF'
module m; initial #1foo $display(1); endmodule
module m; initial #1.55ns $display($realtime); endmodule
module m; initial #(1.5 + 2) $display($realtime); endmodule
module m; initial #1e30 $display(1); endmodule
module m; initial #99999999999999s $display(1); endmodule
module m; enum logic signed [2:0] {A = -1, B = 2} e; initial begin e = A; $display("%0d %0d", e, B); end endmodule
module m; enum int unsigned {A, B} e; initial $display("%0d", B - 5); endmodule
module m; struct packed signed {logic [3:0] a;} s; initial begin s = -1; $display("%0d", s); end endmodule
module s(input int a = 5); initial $display(a); endmodule module m; s u(); endmodule
module s(input wire [3:0] a = 5); initial #1 $display(a); endmodule module m; s u(); endmodule
module m; int d[]; initial d.nosuch(); endmodule
module m; int d[] = '{1, 2}; int q[$]; initial begin q = d.find(x) with (x > 1); $display(q.size()); end endmodule
module m; task t; automatic int a = 1; static int b = a; endtask initial t; endmodule
module m; function int f(int a[2]); return a[1]; endfunction initial $display(f('{1, 2})); endmodule
class c; int x; function new(int a); x = a; endfunction endclass module m; c o = new(5); initial $display(o.x); endmodule
class c #(int W = 3); static function int f; return W; endfunction endclass module m; initial $display(c#(5)::f()); endmodule
module m; initial $display(c::x); endmodule class c; static int x; endclass
module m; int d[]; initial begin d = '{new[3]}; $display(d.size()); end endmodule
module m; int a[4]; initial begin a = '{2{1, 2}}; $display("%p", a); end endmodule
module m; int a[4]; initial a = '{4{1}, 2}; endmodule
module m; int a[4]; initial a = '{0{1}}; endmodule
module m; typedef int t[2]; t x; initial begin x = t'{3, 4}; $display("%p", x); end endmodule
module m; let f(x) = x[1:0] + 1; reg [3:0] r = 7; initial $display(f(r)); endmodule
module m; let f(x) = x + 1; let g(y) = f(y) * 2; initial $display(g(3)); endmodule
module m; let f(x, y = 2) = x[y]; reg [3:0] r = 4; initial $display(f(r), f(.x(r), .y(0))); endmodule
module m; parameter type T = logic [7:0]; T x = '1; initial $display(x); endmodule
package p; event e; endpackage module m; initial begin fork begin @(p::e) $display("e"); end join_none #1 -> p::e; end endmodule
module m; real r = 1.5; int i = 1; initial #(i ? r : 2) $display($realtime); endmodule
module m; int a[2][2]; int i = 1; initial begin a[i][0] <= #1 5; i = 0; #2 $display("%p", a); end endmodule
module m; struct {int a; int b[2];} s; int i = 1; initial begin s.b[i] <= #1 5; i = 0; #2 $display("%p", s); end endmodule
module m; int a[2], b[2] = '{1, 2}; initial begin a <= #1 b; b[0] = 9; #2 $display("%p", a); end endmodule
module m; int a; initial begin a = repeat (2) @(posedge c) 5; $display(a, $time); end reg c = 0; always #1 c = ~c; initial #20 $finish; endmodule
module m; int a[2][3]; initial a = '{'{1, 2, 3}, '{1, 2}}; endmodule
module m; int a[2][3]; initial a = '{default: '{0, 1}}; endmodule
module m; int a[2][3]; initial begin a = '{default: '{0, 1, 2}}; $display("%p", a); end endmodule
module m; int a, b; initial begin '{a, b} = '{1, 2, 3}; end endmodule
module m; int a, b; int c[2] = '{5, 6}; initial begin '{a, b} = c; $display(a, b); end endmodule
module m; int a, b; initial begin {a, b} = '{1, 2}; end endmodule
module m; int x; initial void'(x + 1); endmodule
module m; int x; initial void'(x); endmodule
module m; function int f; return 3; endfunction initial void'(f()); endmodule
class c; int q[$]; function c me; return this; endfunction task go; $display("go"); endtask endclass module m; c o = new; initial begin o.me().go(); o.me().q.push_back(3); $display(o.q.size()); end endmodule
class c; int a[3] = '{1, 2, 3}; function void f; foreach (this.a[i]) $display(a[i]); endfunction endclass module m; c o = new; initial o.f(); endmodule
class b; int a[2] = '{7, 8}; endclass class c extends b; function void f; foreach (super.a[i]) $display(a[i]); endfunction endclass module m; c o = new; initial o.f(); endmodule
module m; struct {int a[2];} s[2]; initial begin s[1].a = '{3, 4}; foreach (s[1].a[i]) $display(s[1].a[i]); end endmodule
class c; function new; return; endfunction endclass module m; c o = new; initial $display(o != null); endmodule
class c; function new; return 5; endfunction endclass module m; c o = new; endmodule
module m; reg a = 0, c = 0; always #1 c = ~c; assert property (@(posedge c) a ##[*] a); initial #5 $finish; endmodule
module m; reg a = 0, c = 0; always #1 c = ~c; assert property (@(posedge c) a ##foo a); initial #5 $finish; endmodule
module m; reg a = 0, c = 0; always #1 c = ~c; assert property (@(posedge c) a ##[1 a); initial #5 $finish; endmodule
module m; reg a = 0, c = 0; default clocking cb @; endclocking initial #5 $finish; endmodule
module m; reg a = 0, c = 0; clocking cb @(posedge c); input a; let x = 1; endclocking initial #5 $finish; endmodule
module m; reg a = 0, c = 0; property p(x, (* foo *) y); x; endproperty initial #5 $finish; endmodule
module m; reg a = 0, c = 0; property p(x,); x; endproperty initial #5 $finish; endmodule
module m; reg a = 0, c = 0; property p(int); @(posedge c) a; endproperty assert property (p(1)); initial #5 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; property p(logic [1:0] x); @(posedge c) x == 1; endproperty assert property (p(a)) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; property p(untyped x); @(posedge c) x; endproperty assert property (p(a)) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; property q; a; endproperty property p(property x); @(posedge c) x; endproperty assert property (p(q)) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; property p(logic signed [3:0] x); @(posedge c) x < 0; endproperty assert property (p(4'hf)) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; property p(reg x[2]); @(posedge c) x[0]; endproperty assert property (p(a)) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; property p(string s); @(posedge c) s == "x"; endproperty assert property (p("x")) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; assert property (@(posedge c) nosuch::p); initial #2 $finish; endmodule
package p; property q(x); x; endproperty endpackage module m; reg a = 1, c = 0; always #1 c = ~c; assert property (@(posedge c) p::q(a)) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; always #1 c = ~c; assert property (@(posedge c) case (a) 1: a; default: 0; endcase) $display("ok"); initial #2 $finish; endmodule
module m; reg a = 1, c = 0; initial begin expect (@(posedge c) a) $display("e"); end always #1 c = ~c; initial #5 $finish; endmodule
module m; reg a = 1, c = 0; initial begin expect (@(posedge c) a a); end endmodule
module m; reg a = 1, c = 0; checker k(input x); assert property (@(posedge c) x); endchecker initial #5 $finish; endmodule
module m; reg a = 1; initial begin wait_order (a, a); end endmodule
module m; initial begin randsequence (main) main : a; a : { $display("a"); }; endsequence end endmodule
module m; covergroup g; endgroup initial $display("cg"); endmodule
module m; initial begin $assertoff(0, m); $assertcontrol(3); $assertkill; $asserton; $display("ok"); end endmodule
module m; assign $assertoff = 1; endmodule
module m; int x = 5; initial begin x++; ++x; x--; $display(x); (x) = 4; $display(x); end endmodule
module m; int x = 5; initial begin x = (x += 2) + 1; $display(x); end endmodule
module m; int x = 5, y; initial begin y = x++ + ++x; $display(x, y); end endmodule
module m; reg [7:0] r = 5; wire w = r inside {[1:3], 5}; initial #1 $display(w); endmodule
module m; string s = "abc"; wire w = s == "abc"; initial #1 $display(w); endmodule
module m; int q[$] = '{1, 2, 3, 4}; int i = 1; initial begin $display("%p", q[i +: 2]); $display("%p", q[i*3 -: 2]); end endmodule
module m; int q[$] = '{1, 2, 3, 4}; int d[]; initial begin d = q[1:$]; $display("%p", d); q[1:2] = '{5, 6}; end endmodule
module m; int a[string]; initial begin a = '{"x": 1, "y": 2, default: 7}; $display(a["x"], a["z"], a.num()); end endmodule
module m; int a[string]; initial a = '{1, 2}; endmodule
module m; int a[int]; initial begin a = '{}; $display(a.num()); end endmodule
module m; int a[real]; endmodule
module m; int d[], e[]; initial begin d = '{1, 2}; e = d; e[0] = 9; $display("%p %p %b", d, e, d == e); end endmodule
module m; int d[][]; initial begin d = new[2]; d[0] = '{1}; d[1] = '{2, 3}; $display("%p", d); $display(d == d); end endmodule
module m; int d[] = '{3, 1, 2}; reg x; initial begin d = x ? d : '{1}; $display("%p", d); end endmodule
module m; int d[]; typedef int t[]; initial begin d = t'('{1, 2}); $display("%p", d); end endmodule
module m; byte d[]; int x; initial begin d = {8'd1, 8'd2}; $display("%p", d); end endmodule
module m; int q[$:2]; initial begin q = '{1, 2, 3, 4, 5}; $display("%p", q); end endmodule
module m; int q[$:-1]; initial q.push_back(1); endmodule
module m; int q[$] = '{3, 1, 2}; initial begin q.sort(x) with (-x); $display("%p", q); q.rsort; $display("%p", q); q.reverse; q.shuffle; $display(q.sum, q.product, q.and, q.or, q.xor); end endmodule
module m; int q[$] = '{3, 1, 2}; int r[$]; initial begin r = q.min; $display("%p", r); r = q.max; r = q.unique; r = q.unique_index; r = q.find_last_index with (item > 1); $display("%p", r); end endmodule
module m; int a[*]; initial begin a[5] = 1; $display(a.num()); foreach (a[i]) $display(i); end endmodule
module m; int d[int][int]; initial begin d[1][2] = 3; foreach (d[i, j]) $display(i, j, d[i][j]); end endmodule
module m; int d[][int]; initial begin d = new[2]; d[1][2] = 3; foreach (d[i, j]) $display(i, j); end endmodule
module m; struct {int a; string s; real r;} s = '{1, "x", 2.5}; initial $display("%p", s); endmodule
module m; struct {int d[];} s; initial begin s.d = '{1, 2}; $display("%p", s); end endmodule
module m; struct {int d[];} a, b; initial $display(a == b); endmodule
module m; struct {int d[];} a = '{default: 0}; initial $display(a.d.size()); endmodule
module m; struct {int d[]; int x;} a; initial begin a = '{d: '{1, 2}, x: 3}; $display("%p", a); end endmodule
module m; int d[]; initial $display($bits(d), $size(d), $left(d), $increment(d)); endmodule
module m; int d[2][]; initial $display($size(d, 2), $size(d)); endmodule
module m; int a[2:5][3]; initial $display($left(a), $right(a), $low(a), $high(a, 2), $increment(a), $dimensions(a), $unpacked_dimensions(a)); endmodule
module m; int a[2:5][3]; int i = 2; initial $display($size(a, i), $size(a, 5), $size(a, 0)); endmodule
module m; int d[][3]; initial $display($size(d, 2)); endmodule
module m; int d[][3]; int i = 1; initial $display($size(d, i)); endmodule
module m; initial $display($typename(int), $typename(logic [3:0])); int q[$]; int a[string]; typedef enum {A, B} e; e x; initial $display($typename(q), $typename(a), $typename(x)); endmodule
module m; struct packed {logic [1:0] a; bit b;} s; union packed {byte a; logic [7:0] b;} u; class c; endclass c o; initial $display($typename(s), $typename(u), $typename(o)); endmodule
module m; typedef logic [3:0] n; n [1:0] w; n a[2]; mailbox #(int) b; int q[$:4]; initial $display($typename(w), $typename(a), $typename(b), $typename(q)); endmodule
module m; initial $display($bits(int), $bits(logic [3:0]), $bits(1.5)); endmodule
module m; string s = "hello"; initial $display(s[1:2]); endmodule
module m; string s = "hello"; int i = 1; initial begin s[i] = "a"; $display(s, s[i], s[9]); end endmodule
module m; string s = "a"; initial begin s = {3{s}}; $display(s, s.len(), s.toupper(), s.compare("b"), s.icompare("AAA")); end endmodule
module m; string s; initial begin s.itoa(5); $display(s); s.hextoa(255); $display(s); s.octtoa(8); s.bintoa(5); $display(s); s.realtoa(1.5); $display(s, s.atoreal()); end endmodule
module m; string s = "x"; initial begin case (s) "x": $display("yes"); default: $display("no"); endcase end endmodule
module m; string s = "x"; initial if (s inside {"y", "x"}) $display("in"); endmodule
module m; string q[$] = '{"a", "b"}; initial $display("a" inside {q}, "c" inside {q}); endmodule
module m; int d[2][] = '{'{1, 2}, '{3}}; initial $display(3 inside {d}, 5 inside {d}); endmodule
module m; int a[int]; initial begin a[4] = 7; $display(7 inside {a}); end endmodule
module m; real q[$] = '{1.5}; initial $display(1.5 inside {q}, 2.5 inside {1.0, [2.0:3.0]}); endmodule
module m; shortreal r = 1.5; initial $display("%f", r); endmodule
module m; reg [3:0] a = 9; initial $display(a ** 2, a ** -1, 2 ** a, -3 ** 3, 3 ** -1); endmodule
module m; reg signed [3:0] a = -8; initial $display(a >>> 1, a <<< 1, a >> 1, a / 0, a % 3); endmodule
module m; int x = 3; reg [3:0] r; initial begin r = 4'b1x0z; casex (r) 4'b1?0?: $display("cx"); endcase casez (r) 4'b1x0?: $display("cz"); endcase end endmodule
module m; int x = 3; initial begin unique case (x) 1: ; 2: ; endcase priority if (x == 1) ; unique if (x == 3) ; else if (x > 2) ; end endmodule
module m; reg [1:0] x = 1; initial case (x) inside [0:1]: $display("in"); default: $display("no"); endcase endmodule
module m; reg [3:0] a; initial begin force a[1] = 1; #1 $display("%b", a); release a[1]; force {a[3], a[0]} = 2'b10; #1 $display("%b", a); release {a[3], a[0]}; end endmodule
module m; reg [3:0] a; int i = 2; initial begin force a[i] = 1; end endmodule
module m; wire [3:0] w = 5; initial begin #1 force w = 9; #1 $display(w); release w; #1 $display(w); end endmodule
module m; reg [3:0] a = 1; initial begin assign a = 3; #1 $display(a); deassign a; a = 7; $display(a); end endmodule
EOF

mkdir r
n=1000
while IFS= read -r line; do
  n=$((n + 1))
  printf '%s\n' "$line" > r/$n.sv
done < c.txt

cat > one.sh <<'EOF'
for f in "$@"; do
  mkdir -p work.$f
  cd work.$f
  rc=0
  nvc --std=2008 --messages=compact -a ../r/$f -e m -r m --stop-time=1us \
    > ../r/$f.msg 2>&1 < /dev/null || rc=$?
  cd ..
  echo $rc > r/$f.rc
done
EOF

(cd r; ls *.sv) | xargs -n 20 -P 8 sh one.sh

# The column of an error at run time depends on the options of the build

n=1000
while IFS= read -r line; do
  n=$((n + 1))
  printf '%s\n' "$line"
  printf 'exit %s\n' "$(cat r/$n.sv.rc)"
  grep -m 6 -E '(error|fatal|failure|warning|note): |Assert|\*\*\*' r/$n.sv.msg \
    | sed -e 's/^[^ ]*[.]sv:/  :/' \
          -e 's/^  :1:[0-9]*: fatal: \([0-9(]\)/  fatal: \1/' || true
done < c.txt > out.txt

diff -u $TESTDIR/regress/gold/syntax7.txt out.txt
