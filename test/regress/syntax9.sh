set -e

# The output of these pieces of Verilog, one per line, and the exit status when
# they are analysed, elaborated and run

cat > c.txt <<'EOF'
module m; int q[$] = '{1, 2}; int s; initial begin s = 0; foreach (q[i]) begin if (i == 1) continue; s += q[i]; end $display(s); end endmodule
module m; string s = "abc"; initial begin s[1] = "X"; $display("%s %0d", s, s[0]); s[9] = "z"; $display(s); end endmodule
module m; string s = "abc"; int i = 1; initial $display("%s", s[i] == "b" ? "yes" : "no"); endmodule
module m; int a[2] = '{3, 4}; wire [63:0] w; assign w = {a[0], a[1]}; initial #1 $display("%h", w); endmodule
module m; reg [7:0] a = 3, b; always_comb b = a ** 2; initial #1 $display(b); endmodule
module m; reg [7:0] a = 200; wire signed [7:0] b = $signed(a) >>> 1; initial #1 $display(b); endmodule
module m; reg [3:0] a = 4'b10x0; initial begin $display("%b %b %b", ~&a, ~|a, ~^a); $display("%b %b", a ~^ 4'b1, a ^~ 4'b1); end endmodule
module m; reg [3:0] a = 4'b10x0, b = 4'b1000; initial $display("%b %b %b %b %b", a == b, a === b, a !== b, a ==? 4'b10?0, a !=? 4'b01?0); endmodule
module m; initial begin $display("%s", $sformatf("%0d %e %f %g", 5, 1.5, 2.5, 0.001)); $display("%5.2f|%-8d|%08h|%0o", 3.14159, 42, 255, 8); end endmodule
module m; time t; initial begin $timeformat(-9, 2, " ns", 10); #5 t = $time; $display("%t|%0t", t, t); $timeformat(3, 0, "", 0); $timeformat(-99, 1, "", 0); $timeformat(-9, 99, "", 0); end endmodule
module m; initial begin $display("%"); $display("%q", 1); $display("%d"); $display("%s", 1.5); $display("%c", 1.5); $display("%b", 1.5); $display("%v", 1.5); end endmodule
module m; wire w; assign (weak1, weak0) w = 1; wire x; assign (pull1, strong0) x = 0; wire z; wire y = 1'bx; initial #1 $display("%v %v %v %v", w, x, z, y); endmodule
module m; wire a; assign (strong1, highz0) a = 1'b0; bufif1 (pull1, pull0) b1(c, 1'b1, 1'bx); wire c; bufif1 b2(d, 1'b0, 1'bx); wire d; initial #1 $display("%v %v %v", a, c, d); endmodule
module m; struct {int a; string s; real r;} p = '{1, "hi", 2.5}; initial begin $display("%p", p); $display("%0p", p); end endmodule
module m; int d[string]; initial begin d["a"] = 1; d["b"] = 2; $display("%p %0d", d, d.num); d.delete("a"); $display("%p", d); end endmodule
module m; int d[*]; initial begin d[5] = 1; $display(d.num()); foreach (d[i]) $display(i); end endmodule
module m; int i, j; initial begin i = $sscanf("12 ab 7", "%d %s %h", j, s, k); $display(i, j, s, k); i = $sscanf("abc", "%d", j); $display(i); i = $sscanf("5x", "%dx%", j); $display(i); i = $sscanf("5", "%q", j); $display(i); end string s; reg [7:0] k; endmodule
module m; int i; reg [7:0] c; real r; initial begin i = $sscanf("q1.5", "%c%f", c, r); $display(i, c, r); i = $sscanf("1x0z 17", "%b %o", c, i); $display("%b %0d", c, i); i = $sscanf("1 2", "%*d %d", c); $display(i, c); end endmodule
module m; initial begin $display($cos(0.0), $tan(0.0), $sin(0.0)); $display($acos(1.0), $asin(0.0), $atan(0.0), $atan2(0.0, 1.0), $hypot(3.0, 4.0)); $display($sinh(0.0), $cosh(0.0), $tanh(0.0), $asinh(0.0), $acosh(1.0), $atanh(0.0)); end endmodule
module m; initial begin $display($clog2(0), $clog2(1), $clog2(9), $clog2(64'h1_0000_0000)); $display($ln(1.0), $log10(100.0), $exp(0.0), $sqrt(4.0), $pow(2.0, 3.0), $floor(1.7), $ceil(1.2)); end reg [31:0] a = 9; initial #1 $display($clog2(a)); endmodule
module m; int f, r; initial begin f = $fopen("nosuch/file", "r"); r = $ferror(f, s); $display(f, r != 0); f = $fopen("x.txt", "w"); $fwrite(f, "ab"); $fflush(f); r = $ferror(f, s); $display(r); $fclose(f); $fclose(f); end string s; endmodule
module m; int f; initial f = $fopen("x", "zz"); endmodule
module m; int f; initial begin $fdisplay(12345, "x"); end endmodule
module m; int f; initial begin $fclose(77); end endmodule
module m; int c; initial c = $fgetc(1234); endmodule
module m; int f; reg [7:0] a[4]; reg [15:0] w; int n; initial begin f = $fopen("b.bin", "wb"); $fwrite(f, "abcdef"); $fclose(f); f = $fopen("b.bin", "rb"); n = $fread(w, f); $display("%0d %h", n, w); n = $fread(a, f, 1, 2); $display("%0d %h %h", n, a[1], a[2]); n = $fread(a, f, 9); $display(n); $display($ftell(f), $feof(f)); n = $fseek(f, 0, 0); n = $rewind(f); $display($fgetc(f), $ungetc("z", f), $fgetc(f)); end endmodule
module m; initial $fread(5); endmodule
module m; int i; initial i = $fread(i, 3.5); endmodule
module m; reg [7:0] a[4]; initial $readmemh("nofile.hex", a); endmodule
module m; reg [7:0] a[4]; int f; initial begin f = $fopen("a.hex", "w"); $fdisplay(f, "@zz 11"); $fclose(f); $readmemh("a.hex", a); end endmodule
module m; reg [7:0] a[4]; int f; initial begin f = $fopen("a.hex", "w"); $fdisplay(f, "// c\n/* d */ 11 @2 22 / 33"); $fclose(f); $readmemh("a.hex", a); $display("%p", a); $writememh("o.hex", a, 1, 2); $readmemb("o.hex", a); end endmodule
module m; string s; int i; initial begin if ($value$plusargs("X=%d", i)) $display(i); if (!$test$plusargs("Y")) $display("no Y"); if ($value$plusargs("X=%q", i)) ; if ($value$plusargs("X", i)) ; end endmodule
module m; initial begin $dumpfile("x.vcd"); $dumpvars; $dumpoff; $dumpon; $dumpall; $dumpflush; $dumplimit(100); #1 $finish; end reg r = 0; endmodule
module m; reg r = 0; initial begin $dumpvars(1); $dumpvars(0, m); $dumpvars(0, m.r); #1 $finish(2); end endmodule
module m; int s = 1, x; initial begin x = $dist_uniform(s, 1, 10); x = $dist_normal(s, 5, 2); x = $dist_poisson(s, 5); x = $dist_exponential(s, 5); x = $dist_chi_square(s, 5); x = $dist_t(s, 5); x = $dist_erlang(s, 2, 5); x = $random(s); x = $urandom(5); x = $urandom_range(5, 2); $display(x >= 2 && x <= 5); end endmodule
module m; int x; initial x = $dist_uniform(); endmodule
module m; int x; initial x = $dist_uniform(5, 1, 2); endmodule
module m; int n = 0; initial begin repeat (50) randcase 1: n++; 0: $display("bad"); 3: n++; endcase $display(n); randcase 0: ; endcase end endmodule
module m; initial begin $printtimescale; $printtimescale(m); end endmodule
module m; reg [8*3:1] s = "a c"; initial begin $display("%s|%0s|%10s", s, s, s); $display("%s", 24'h004142); $write("%m\n"); $display("%l"); end endmodule
module m; real r; reg [63:0] b; initial begin b = $realtobits(1.5); r = $bitstoreal(b); $display(r, $rtoi(2.9), $itor(3)); $display("%h", $shortrealtobits(1.5)); $display($bitstoshortreal(32'h3fc00000)); end endmodule
module m; shortreal r = 1.5; realtime t; shortint s = -5; longint l = 5; byte b = 255; initial begin t = 2.5; $display(r, t, s, l, b); end endmodule
module m; initial begin $display("%b", 4'b1x0z + 1); $display("%0d %0d", -7 / 2, -7 % 2); $display("%0d", 5 / 0); $display("%0d", 8'sd5 % 0); end endmodule
module m; reg signed [3:0] a = -8, b = 0; initial begin $display("%b %b", a / b, a % b); $display("%b %b", a / 2, a % 3); end endmodule
module m; reg signed [69:0] a = -5, b = 3; initial begin $display(a / b, a % b, a > b, a < b, a >= b, a <= b); $display("%h %h", a >>> 1, a << 2); $display("%0d", a * b); end endmodule
module m; reg [99:0] a = 100'hf_ffff_ffff_ffff_ffff_ffff_ffff, b = 3; initial begin $display("%h", a / b); $display("%h", a % b); $display("%h", a ** 2); $display("%0d", a); $display("%h", a + 1); $display("%h", -a); end endmodule
module m; reg [99:0] a = 100'bx, b = 100'b1; initial begin $display("%b", a && b, a || b, !a, a && 1'b0, a || 1'b1); $display("%b", |a, &a, ^a); end endmodule
module m; reg x = 1'bx, z = 1'bz, o = 1, n = 0; initial $display("%b%b%b%b %b%b%b%b", x && o, x && n, z && x, o && o, x || o, x || n, z || x, n || n); endmodule
module m; wire logic [3:0] a = 5; wire integer i = 3; initial #1 $display(a, i); endmodule
module m; uwire [1:0] u = 2; tri t = 1; tri0 t0; tri1 t1; wand wa; wor wo; assign wa = 1; assign wa = 0; assign wo = 1; assign wo = 0; supply0 s0; supply1 s1; trireg tr; initial #1 $display("%b%b%b%b%b%b%b%b%b", u, t, t0, t1, wa, wo, s0, s1, tr); endmodule
module m; wire a; tran t(a, b); wire b; assign a = 1; rtran r(c, b); wire c; tranif1 t1(d, b, 1'b1); wire d; tranif0 t0(e, b, 1'b1); wire e; initial #1 $display("%b%b%b%b", b, c, d, e); endmodule
module m; wire [3:0] a, b; assign a = 5; tran t[3:0](a, b); initial #1 $display("%b", b); endmodule
module m; wire [3:0] a, b; tranif1 #5 t[3:0](a, b, 1'b1); endmodule
module m; wire o1, o2, o3, o4, o5; reg d = 1, g = 1, p = 0; nmos n(o1, d, g); pmos q(o2, d, p); rnmos rn(o3, d, g); rpmos rp(o4, d, p); cmos c(o5, d, g, p); initial #1 $display("%v %v %v %v %v", o1, o2, o3, o4, o5); endmodule
module m; wire o1; reg d = 1, g = 1, p = 0; rcmos c(o1, d, g, p); nmos bad(o1); cmos (o1, d, g); endmodule
module m; wire [3:0] o; reg [3:0] d = 5; reg g = 1; nmos n[3:0](o, d, g); initial #1 $display("%b", o); endmodule
module m; wire [3:0] o; reg [2:0] d = 5; reg g = 1; nmos n[3:0](o, d, g); endmodule
module m; wire [3:0] o; reg [2:0] d = 5; and n[3:0](o, d, 1'b1); endmodule
module m; wire o; pullup (strong1) p1(o); pulldown (strong0) p2(q); wire q; pullup p3(r), p4(t); wire r, t; pulldown (weak0, strong1) p5(u); wire u; initial #1 $display("%v %v %v %v", o, q, r, u); endmodule
module m; wire o, p; reg a = 1, b = 1; and #(1, 2) g1(o, a, b); xnor #3 g2(p, a, b); initial begin $monitor("%0t %b %b", $time, o, p); #5 a = 0; #10 $monitoroff; a = 1; #5 $monitoron; #5 $finish; end endmodule
module m; wire o; reg a = 1; notif1 #(1, 2, 3) g(o, a, e); reg e = 1; initial begin #5 $display(o); e = 0; #5 $display(o); end endmodule
module m; wire (strong1, weak0) #2 w = 1; wire vectored [3:0] v = 3; wire scalared [3:0] s = 4; initial #5 $display(w, v, s); endmodule
module m; wire [1:0] w; buf b(w[0], w[1], 1'b1); initial #1 $display("%b", w); endmodule
module m; event e, f; initial begin #1 ->> e; ->> #2 f; end always @(e) $display("e %0t", $time); always @(f) $display("f %0t", $time); endmodule
module m; event e; initial begin #1 -> e; #0 $display(e.triggered); end initial wait (e.triggered) $display("tr"); endmodule
module m; event e; initial e = null; endmodule
module m; event e[2]; initial begin #1 -> e[0]; end initial @(e[0]) $display("0"); int i = 0; initial @(e[i]) $display("i"); endmodule
module m; event e; initial -> e[1]; endmodule
module m; reg r; initial -> r; endmodule
module m; event e; initial $display(e + 1); endmodule
module m; initial begin : b fork : f begin #5 $display("no"); end begin #1 disable f; end join $display("%0t", $time); end endmodule
module m; initial begin fork : f int k = 5; #1 $display(k); join_any wait fork; disable fork; $display("done"); end endmodule
module m; task t; begin : b disable t; end endtask initial begin t; $display("x"); disable nosuch; end endmodule
module m; initial begin : a #1 $display("a"); end initial begin disable a; end initial begin #2 disable m.a; end endmodule
module m; int i; initial begin i = 0; do i++; while (i < 5); $display(i); forever begin if (i == 8) break; i++; end $display(i); repeat (3) i--; $display(i); while (1) begin i--; if (i < 0) break; else continue; end $display(i); end endmodule
module m; initial begin for (int i = 0, j = 5; i < j; i++, j--) $display(i, j); for (;;) break; end endmodule
module m; int i; initial for (i = 0; i < 2; ) i += 1; endmodule
module m; function automatic int f(int n); return n < 2 ? 1 : n * f(n - 1); endfunction initial $display(f(5)); localparam P = f(4); initial $display(P); endmodule
module m; function void v(); $display("v"); endfunction initial begin v(); void'(g()); end function int g; g = 5; endfunction initial $display(v() + 1); endmodule
module m; task t(input int a, output int b, inout int c, ref int d); b = a + 1; c = c + 1; d = d + 1; endtask int x, y = 1, z = 1; initial begin t(1, x, y, z); $display(x, y, z); end endmodule
module m; task automatic t(input int a, output int b, inout int c, ref int d, const ref int e); b = a + 1; c = c + 1; d = d + e; endtask int x, y = 1, z = 1; initial begin t(1, x, y, z, x); $display(x, y, z); end endmodule
module m; function int f(input int a, b = 2); return a + b; endfunction initial begin $display(f(1), f(1, 5), f(.b(1), .a(2)), f(1, )); $display(f()); end endmodule
module m; function int f(int a); return a; endfunction initial $display(f(1, 2)); endmodule
module m; function int f(int a); return a; endfunction initial $display(f(.b(1))); endmodule
module m; task t; endtask initial $display(t); endmodule
module m; task t; endtask initial $display(t()); endmodule
module s; endmodule module m; s u(); initial $display(u); endmodule
module m; initial $display($nosuch(1)); endmodule
module m; initial $nosuch(1); endmodule
module m; int x = $stime; initial begin $stop(0); end endmodule
module m; initial $exit; endmodule
program p; initial $exit; endprogram module m; p u(); endmodule
module m; function void f; $exit; endfunction initial f(); endmodule
module m; reg [7:0] a = 1; wire [7:0] b; assign #(1, 2) b = a; initial begin #5 a = 0; #1 $display(b); #2 $display(b); end endmodule
module m; reg [7:0] a = 1; initial begin a = #2 5; a <= @(posedge c) 6; #1 $display(a); #5 $display(a); end reg c = 0; initial #4 c = 1; endmodule
module m; reg c = 0; reg [1:0] d = 0; always #5 c = ~c; always @(posedge c iff d == 1) $display("%0t", $time); initial begin #12 d = 1; #20 $finish; end endmodule
module m; reg c = 0; initial begin wait (c) $display("c"); end initial #1 c = 1; initial begin @(negedge c, posedge c) $display("edge"); @(edge c) $display("e2"); end initial #2 c = 0; endmodule
module m; initial @* $display("never"); initial @(*) $display("never"); endmodule
module m; string s; initial begin @(s) $display("s=%s", s); end initial #1 s = "x"; endmodule
module m; int d[]; initial @(d) $display("d"); initial #1 d = new[3]; endmodule
module m; int d[]; initial @(d.size()) $display("d"); initial #1 d = new[3]; endmodule
module m; semaphore s = new(1); initial begin s.get(1); $display(s.try_get()); s.put(1); $display(s.try_get()); end initial @(s) ; endmodule
module m; mailbox b = new; initial begin b.put(5); b.put("x"); $display(b.num()); end int i; initial begin #1 b.get(i); $display(i); $display(b.try_peek(i)); end endmodule
module m; mailbox #(int) b = new(2); int x; initial begin b.put(1); b.put(2); $display(b.try_put(3)); b.peek(x); b.get(x); $display(x); end endmodule
module m; process p; initial begin p = process::self(); $display(p.status() == process::RUNNING); fork begin #5 $display("no"); end join_none p.kill(); end endmodule
module m; typedef enum {A, B, C} t; t e = A; initial begin $display(e.name, e.next, e.last, e.first, e.prev, e.num); e = e.next(2); $display("%s %p", e.name(), e); e = t'(9); $display("[%s]", e.name()); end endmodule
module m; typedef enum {A[3], B[2:4], C[5:4]} t; initial $display(A0, A2, B2, B4, C5, C4); endmodule
module m; typedef enum bit [1:0] {A, B, C, D, E} t; endmodule
module m; typedef enum {A, B = 0} t; endmodule
module m; typedef enum {A, B} t; t e; initial begin e = 1; if (!$cast(e, 5)) $display("bad"); $display($cast(e, 1)); e = 5; end endmodule
module m; typedef union packed {logic [7:0] a; struct packed {logic [3:0] h, l;} s;} u; u x; initial begin x.a = 8'h5a; $display("%h %h", x.s.h, x.s.l); $display("%p", x); end endmodule
module m; typedef union tagged {int a; real b;} u; u x; initial begin x = tagged a 5; end endmodule
module m; typedef union {int a; real b;} u; u x; initial begin x.a = 5; $display(x.a); end endmodule
module m; struct packed {real r;} s; endmodule
module m; struct packed {string r;} s; endmodule
module m; struct packed {int a[2];} s; endmodule
module m; struct {int a; int a;} s; endmodule
module m; struct {int a;} s; initial s.b = 1; endmodule
module m; struct {int a;} s; initial s = '{b: 1}; endmodule
module m; struct {int a, b;} s; initial begin s = '{int: 5}; $display("%p", s); s = '{default: 0, b: 2}; $display("%p", s); end endmodule
module m; struct {int a, b;} s; initial s = '{1}; endmodule
module m; struct {int a, b;} s; initial s = '{1, 2, 3}; endmodule
module m; struct {int a, b;} s; initial s = '{a: 1}; endmodule
module m; int s; initial s = '{a: 1}; endmodule
module m; int a[3]; initial begin a = '{0: 5, default: 1}; $display("%p", a); a = '{7: 1, default: 2}; end endmodule
module m; int a[3]; initial begin a = '{1: 5}; end endmodule
module m; logic [1:0][3:0] a; initial begin a = '{4'h1, 4'h2}; $display("%h", a); a[1] = 7; $display("%h %h", a, a[1][2:1]); a = '{default: 3}; $display("%h", a); end endmodule
module m; int a[2][3]; initial begin a = '{'{1, 2, 3}, '{default: 7}}; $display("%p", a); a[0] = '{3{4}}; $display("%p", a[0]); $display("%0d", $size(a, 2)); end endmodule
module m; int a[2], b[3]; initial a = b; endmodule
module m; int a[2]; byte b[2]; initial a = b; endmodule
module m; int a[2]; initial a = 5; endmodule
module m; int a[2]; initial $display(a + 1); endmodule
module m; int a[2], b[2]; initial begin $display(a == b); $display(a < b); end endmodule
module m; int a[]; int b[2] = '{1, 2}; initial begin a = b; $display("%p", a); b = a; a = new[3](a); $display("%p", a); b = a; end endmodule
module m; int q[$:2]; initial begin q.push_back(1); q.push_back(2); q.push_back(3); q.push_back(4); $display("%p", q); q = {}; $display(q.size()); q = {q, 5}; q = {6, q}; $display("%p", q); end endmodule
module m; int q[$] = '{5, 3, 9}; initial begin q.sort; $display("%p", q); q.rsort(); $display("%p", q); q.reverse; $display("%p", q); $display(q.sum, q.product, q.and, q.or, q.xor); $display("%p %p", q.min, q.max);  $display(q.size); end endmodule
module m; int q[$] = '{5, 3, 9, 3}; initial begin $display("%p", q.unique); $display("%p", q.unique_index); $display("%p", q.find_index(x) with (x == 3)); $display("%p", q.find_first with (item > 4)); $display("%p", q.find_last_index with (item == 3)); $display(q.sum with (item > 3 ? 1 : 0)); end endmodule
module m; int q[$] = '{5, 3, 9, 3}; initial begin $display("%p", q[1:2]); $display("%p", q[1:$]); $display("%p", q[$-1:$]); $display(q[$], q[0]); $display("%p", q[3:1]); q.insert(1, 7); q.delete(0); $display("%p", q); $display(q.pop_front(), q.pop_back()); q.delete(); $display(q.pop_front()); end endmodule
module m; int q[$]; initial q.insert(9, 1); endmodule
module m; int q[$]; initial q.delete(9); endmodule
module m; int q[$]; initial q.push_back("abc", 2); endmodule
module m; int q[$]; string s; initial q.push_back(s); endmodule
module m; int q[$]; initial $display(q.delete()); endmodule
module m; string q[$] = '{"b", "a"}; initial begin q.sort(); $display("%p", q); $display(q.sum()); end endmodule
module m; string s = "Hello"; initial begin $display(s.len, s.toupper(), s.tolower(), s.substr(1, 2), s.getc(1), s.compare("a"), s.icompare("HELLO")); s.putc(0, "J"); $display(s); s.itoa(5); $display(s); s.hextoa(255); $display(s); s.octtoa(8); $display(s); s.bintoa(5); $display(s); s.realtoa(1.5); $display(s); $display("12".atoi()); end endmodule
module m; string s = "12", t; initial begin $display(s.atoi(), s.atohex(), s.atooct(), s.atobin(), s.atoreal()); t = {s, "x", s}; $display(t); t = {3{"ab"}}; $display(t); $display(s < t, s == "12", s != t, s >= t, s <= t, s > t); end endmodule
module m; string s; initial begin s.nosuch(); end endmodule
module m; string s; initial begin s = 65; $display(s); s = "a"; $display(s + 1); end endmodule
module m; string s = "abc"; initial begin case (s) "abc": $display("1"); default: $display("2"); endcase $display(s inside {"x", "abc"}); $display(s ? 1 : 0); end endmodule
module m; wire c, d; assign (strong1, highz0) a = 1'b0; wire a; endmodule
module m; wire a, c, d; assign (strong1, highz0) a = 1'b0; bufif1 (pull1, pull0) b1(c, 1'b1, 1'bx); bufif1 b2(d, 1'b0, 1'bx); initial #1 $display("%v %v %v", a, c, d); endmodule
module m; string s; reg [7:0] k; int i, j; initial begin i = $sscanf("12 ab 7", "%d %s %h", j, s, k); $display(i, j, s, k); i = $sscanf("abc", "%d", j); $display(i); i = $sscanf("5x", "%dx%", j); $display(i); i = $sscanf("5", "%q", j); $display(i); i = $sscanf("5 b", "%d a", j); $display(i); end endmodule
module m; string s; int f, r; initial begin f = $fopen("nosuch/file", "r"); r = $ferror(f, s); $display(f, r != 0); f = $fopen("x.txt", "w"); $fwrite(f, "ab"); $fflush(f); r = $ferror(f, s); $display(r); $fclose(f); $fclose(f); end endmodule
module m; wire a, b, c, d, e; tran t(a, b); assign a = 1; rtran r(c, b); tranif1 t1(d, b, 1'b1); tranif0 t0(e, b, 1'b1); initial #1 $display("%b%b%b%b", b, c, d, e); endmodule
module m; wire o, q, r, t, u; pullup (strong1) p1(o); pulldown (strong0) p2(q); pullup p3(r), p4(t); pulldown (weak0, strong1) p5(u); initial #1 $display("%v %v %v %v", o, q, r, u); endmodule
module m; wire u; pulldown (strong1, weak0) p5(u); initial #1 $display("%v", u); endmodule
module m; wire u; pulldown (strong1) p5(u); endmodule
module m; wire o; reg a = 1, e = 1; notif1 #(1, 2, 3) g(o, a, e); initial begin #5 $display(o); e = 0; #5 $display(o); end endmodule
module m; reg [7:0] a = 1; reg c = 0; initial begin a = #2 5; a <= @(posedge c) 6; #1 $display(a); #5 $display(a); end initial #4 c = 1; endmodule
module m; int d[int]; initial begin d[5] = 1; if (d.exists(5)) $display("y"); d.nosuch(); end endmodule
module m; int d[int], i; initial begin d[5] = 1; d[9] = 2; if (d.first(i)) do $display(i, d[i]); while (d.next(i)); $display(d.last(i), i, d.prev(i), i, d.prev(i)); $display(d[7]); end endmodule
module m; int d[int] = '{default: 7}, e[int]; initial begin e = d; $display(e[1], e.num); e = '{1: 2, 3: 4, default: 5}; $display("%p", e); $display(e[9]); d = e; e.delete(); $display(d.num, e.num, d == e); end endmodule
module m; int d[int]; initial begin d = '{1, 2}; end endmodule
module m; int d[string]; initial begin d = '{"a": 1, "b": 2}; foreach (d[k]) $display(k, d[k]); d = '{}; $display(d.num); end endmodule
module m; int d[real]; endmodule
module m; string d[string]; initial begin d["x"] = "y"; $display(d["x"], d["z"]); end endmodule
module m; int a[2][int]; initial begin a[0][5] = 1; a[1][6] = 2; $display(a[0].num, a[1][6]); end endmodule
module m; int a[int][2]; initial begin a[5][1] = 3; $display("%p", a[5]); end endmodule
module m; int a[][2]; initial begin a = new[2]; a[1] = '{4, 5}; $display("%p", a); a[1][0]++; $display(a[1][0]); end endmodule
module m; int a[2][]; initial begin a[0] = new[2]; a[0][1] = 7; $display("%p", a); end endmodule
module m; int a[][]; initial begin a = new[2]; a[0] = new[1]; a[0][0] = 7; $display("%p", a); a = '{'{1, 2}, '{3}}; $display("%p %0d", a, a[1].size); foreach (a[i, j]) $display(i, j, a[i][j]); end endmodule
module m; int q[$][$]; initial begin q.push_back('{1, 2}); q.push_back('{}); $display("%p", q); q[1].push_back(5); $display("%p", q); end endmodule
module m; typedef struct {int a; int q[$];} t; t s; initial begin s.q.push_back(3); s.a = 1; $display("%p", s); $display(s.q[0], s.q.size()); end endmodule
module m; typedef struct {int a; int d[];} t; t s[2]; initial begin s[1].d = new[2]; s[1].d[0] = 4; $display("%p", s); end endmodule
module m; typedef struct {string s; int a;} t; t q[$]; initial begin q.push_back('{"x", 1}); q.push_back('{s: "y", a: 2}); $display("%p", q); q[0].a = 9; $display(q[0].a, q[1].s); end endmodule
module m; typedef struct packed {logic [3:0] a; logic [3:0] b;} t; t [1:0] x; initial begin x = 16'h1234; $display("%h %h", x[1].a, x[0].b); x[0] = '{a: 5, b: 6}; $display("%h", x); $display("%p", x); end endmodule
module m; typedef logic [3:0] nib; typedef nib [1:0] pair; pair p; initial begin p = 8'h5a; $display("%h", p[1]); p[1][0] = 0; $display("%h", p); end endmodule
module m; int a[4] = '{1, 2, 3, 4}; initial begin $display("%p", a[1:2]); a[0:1] = a[2:3]; $display("%p", a); a[1+:2] = '{8, 9}; $display("%p", a); end endmodule
module m; int a[4]; int i = 1; initial begin a[i+:2] = '{8, 9}; $display("%p", a); a[i-:2] = '{1, 2}; $display("%p", a); a[i:3] = '{1, 2}; end endmodule
module m; int a[3:0]; initial a[0:1] = '{1, 2}; endmodule
module m; reg [7:0] a = 8'h5a; int i = 2; initial begin $display("%h %h", a[i+:4], a[i-:2]); a[i+:2] = 0; $display("%h", a); a[i-:2] = 3; $display("%h", a); a[6:9] = 1; end endmodule
module m; reg [7:0] a = 8'h5a; int i = 2; initial begin $display("%h", a[i:0]); end endmodule
module m; reg [7:0] a = 8'h5a; initial begin $display("%h %h", a[9], a[9:6]); $display("%h", a[2'bx]); end endmodule
module m; wire [7:0] a = 8'h5a; wire [3:0] b = a[7:4]; wire c = a[9]; wire [1:0] d = a[8:7]; initial #1 $display("%h %b %b", b, c, d); endmodule
module m; localparam P = 8'h5a; localparam [0:7] Q = 8'h5a; localparam R = P[9]; initial $display("%h %h", P[7:4], Q[0:3]); endmodule
module m; localparam P = 8'h5a, A = P[3:0], B = P[4+:4], C = P[7-:4], D = P[1]; initial $display("%h %h %h %b", A, B, C, D); endmodule
module m; localparam int P[3] = '{1, 2, 3}; localparam Q = P[1]; localparam R = P[5]; initial $display(Q, P[2]); endmodule
module m; localparam int P[3] = '{1, 2, 3}; int i = 1; initial begin $display(P[i], P[3]); $display("%p", P); end endmodule
module m; parameter int P[2][2] = '{'{1, 2}, '{3, 4}}; localparam int Q[2] = P[1]; initial $display(P[1][0], Q[1]); endmodule
module m; parameter int P[2] = 5; endmodule
module m; int v = 1; parameter int P[2] = '{v, 2}; endmodule
module m; int v = 1; localparam P = v; endmodule
module m; function int f(); $display("x"); return 1; endfunction localparam P = f(); initial $display(P); endmodule
module m; localparam P = $clog2(9) + $bits(int) + $size(P); endmodule
module m; localparam P = Q, Q = P; endmodule
module m; localparam real R = 1.5; localparam S = R * 2; localparam int T = S; localparam string U = "ab"; localparam V = {U, "c"}; initial $display(S, T, U, V); endmodule
module m; localparam A = 4'bx01z, B = ^A, C = &A, D = |A, E = !A, F = ~A, G = -4'd3, H = A === 4'bx01z, I = A ? 1 : 2; initial $display("%b %b %b %b %b %0d %b %0d", B, C, D, E, F, G, H, I); endmodule
module m; localparam A = 5 / 0, B = 7 % 0, C = 2 ** -1, D = 0 ** 0, E = -3 ** 2, F = 1 << 40, G = -8 >>> 1, H = 5 > 3 && 2 < 1; initial $display(A, B, C, D, E, F, G, H); endmodule
module m; localparam A = {2{4'h5}}, B = {A, 4'h3}, C = {0{1'b1}}; initial $display("%h %h", A, B); endmodule
module m; localparam A = {-1{4'h5}}; endmodule
module m; int i = 1; localparam A = {i{4'h5}}; endmodule
module m; localparam type T = int; localparam W = $bits(T); T x = 5; initial $display(W, x, $typename(T), $typename(x), $typename(3.5)); endmodule
module m; typedef struct packed signed {logic [3:0] a; bit [1:0][2:0] b;} t; t x; typedef enum {A, B} e; e y; int z[3]; int d[]; int q[$]; int as[string]; initial begin $display("%s|%s|%s", $typename(x), $typename(y), $typename(z)); $display("%s|%s|%s", $typename(d), $typename(q), $typename(as)); end endmodule
module m; class c; endclass c o; event e; string s; chandle h; initial begin $display("%s|%s|%s|%s", $typename(o), $typename(e), $typename(s), $typename(h)); end endmodule
module m; typedef union packed {int a; logic [31:0] b;} u; u x; logic signed [3:0] l; reg r; time t; real rr; initial $display("%s|%s|%s|%s|%s", $typename(x), $typename(l), $typename(r), $typename(t), $typename(rr)); endmodule
module m; int a[4][2]; logic [7:4] v; initial begin $display($left(v), $right(v), $low(v), $high(v), $increment(v), $size(v), $dimensions(a), $unpacked_dimensions(a), $bits(a)); $display($left(a, 2), $right(a, 3), $left(a, 4)); $display($size(a, 0)); end endmodule
module m; int q[$] = '{1, 2}; int d[] = '{3}; int i = 1; initial begin $display($left(q), $right(q), $size(q), $low(q), $high(q), $increment(q)); $display($size(d), $right(d), $dimensions(d), $bits(d)); $display($size(q, i)); end endmodule
module m; int a[2]; int i = 1; initial $display($size(a, i)); endmodule
module m; string s = "abc"; initial $display($size(s), $left(s), $bits(s)); endmodule
module m; initial $display($bits(5), $bits(8'h1), $bits("ab"), $bits(1.5), $bits({4'h1, 3'b0})); endmodule
module m; logic [3:0] a = 5; initial begin $display($countones(a), $onehot(a), $onehot0(a), $isunknown(a), $countbits(a, '1, 'x)); $display($signed(a), $unsigned(-1)); $display(signed'(a), unsigned'(a), 8'(a), int'(2.7), real'(3), string'("a"), logic'(3)); end endmodule
module m; int a = 1; initial begin $display($cast(a, 2.6), a); $cast(a, "x"); a = 0; $display($isunboundeda); end endmodule
module m; parameter P = $; initial $display($isunbounded(P)); endmodule
module m; int a, b; initial begin a = (b = 3) + 1; $display(a, b); a = (b += 2); $display(a, b); $display(a++ + ++b, a, b); $display((a = 5), a--); end endmodule
module m; int a = 5; initial begin a += 1; a -= 2; a *= 3; a /= 2; a %= 4; a <<= 3; a >>= 1; a <<<= 2; a >>>= 1; a |= 3; a &= 6; a ^= 1; $display(a); end endmodule
module m; real a = 5; initial begin a += 1; a -= 2; a *= 3; a /= 2; $display(a); a++; $display(a, a > 2, a == 7, a != 7, a < 1, a >= 7, a <= 7, !a, a && 1, a || 0, -a, +a, a ** 2, a ? 1 : 2); end endmodule
module m; real a = 5; initial a %= 2; endmodule
module m; real a = 5; initial $display(a[1]); endmodule
module m; real a = 5; initial $display(a & 1, ~a); endmodule
module m; real a = 5; initial $display({a, 1'b1}); endmodule
module m; real a = 5; initial a <<= 1; endmodule
module m; string a = "x"; initial a += 1; endmodule
module m; reg [7:0] a; initial {a[3:0], a[7:4]} = 8'h5a; initial #1 $display("%h", a); endmodule
module m; reg [7:0] a = 8'h12; int q[$]; initial begin $display("%h", {<<{a}}); $display("%h", {<<4{a}}); $display("%h", {>>{a, 4'h5}}); {<<4{a}} = 8'h34; $display("%h", a); {>>{q}} = 64'h0000000100000002; $display("%p", q); end endmodule
module m; reg [31:0] a = 32'h11223344; byte b[4]; initial begin {>>{b}} = a; $display("%p", b); a = {<<byte{b}}; $display("%h", a); $display("%h", {<<16{a}}); end endmodule
module m; int i = 3; reg [7:0] a = 5; initial $display("%h", {<<i{a}}); endmodule
module m; real r = 1; initial $display("%h", {<<{r}}); endmodule
module m; logic [3:0] a = 4'b1x0z; initial begin casez (a) 4'b1?0?: $display("z1"); default: $display("zd"); endcase casex (a) 4'b1100: $display("x1"); endcase case (a) 4'b1x0z: $display("c1"); endcase case (a) inside [1:3], 4'b1???: $display("i1"); default: $display("id"); endcase end endmodule
module m; int a = 3; initial begin case (a) inside [1:3]: $display("in"); 7, 9: $display("79"); endcase unique case (a) 1: ; 2: ; endcase priority case (a) 3: $display("p"); 3: $display("q"); endcase unique case (a) 3: $display("p"); 3: $display("q"); endcase unique0 case (a) 1: ; endcase end endmodule
module m; int a = 3; initial begin unique if (a == 1) ; else if (a == 2) ; priority if (a == 1) ; else if (a == 2) ; unique if (a == 3) $display(1); else if (a > 2) $display(2); else ; unique0 if (a == 1) ; end endmodule
module m; int a = 3; initial begin case (1) a == 3: $display("t"); default: ; endcase case (a) endcase case (a) default: $display("d"); default: $display("e"); endcase end endmodule
module m; real a = 3; initial begin case (a) 3: $display("t"); default: ; endcase if (a) $display("r"); while (a) a = a - 1; $display(a); end endmodule
module m; int i = 3; int a[3] = '{1, 3, 5}; int q[$] = '{3}; initial $display(i inside {a}, i inside {[4:$]}, i inside {q, 7}, 2.5 inside {[1:3]}, i inside {1, [2:4]}, 4'b1x01 inside {4'b1?01}); endmodule
module m; initial begin assert (0); assert (1) $display("ok"); assert (0) else $error("e%0d", 1); assert (0) else $warning("w"); assert (0) else $info("i"); assume (0); cover (1) $display("c"); assert #0 (0) else $display("d"); end endmodule
module m; initial begin #1 $fatal(1, "bye %0d", 3); end endmodule
module m; initial $error; initial $warning(); initial $info("%m"); initial #1 $fatal; endmodule
module m; $error("elab %0d %s", 5, "x"); endmodule
module m; $warning("w %h %b %o %c %t", 255, 3, 8, 65, 5); $info("i %5d|%-5d|%05d|%0d", 1, 2, 3, 4); if (1) $info("%d %d", 4'bx, 4'bz); $info("%d %d %s", 4'b1x, 4'bz1, 24'h414243); endmodule
module m; $info("%e %f %g", 5, 5, 5); $info(5, 6); $info("%%", ,3); $info("%z", 1); $info("%p", 1); $info("%d"); endmodule
module m; int v; $info("%d", v); endmodule
module m; $fatal(0, "f"); endmodule
module m; $fatal; endmodule
module m; generate for (genvar i = 0; i < 2; i++) begin : g reg [i:0] r = i; initial #1 $display("%m %0d", r); end endgenerate initial #2 $display(g[1].r); endmodule
module m; genvar i; for (i = 0; i < 2; i = i + 1) if (i == 1) initial $display("one"); else initial $display("other"); case (2) 1: initial $display(1); 2, 3: initial $display(23); default: ; endcase endmodule
module m; genvar i; for (i = 0; i < 2; i = i) ; endmodule
module m; for (genvar i = 4; i > 0; i >>= 1) initial $display(i); for (genvar i = 1; i < 9; i *= 2) initial #1 $display(i); endmodule
module m; int v = 1; if (v) initial $display("x"); endmodule
module m; int v = 1; for (genvar i = 0; i < v; i++) initial $display("x"); endmodule
module m; begin : g wire x = 1; end initial #1 $display(g.x); endmodule
module m; generate begin : g end : h endgenerate endmodule
module m; generate begin end : h endgenerate endmodule
module m; if (1) begin : g end else begin : g end if (0) begin : g end endmodule
module m; initial begin : a end : b endmodule
module m; endmodule : n
module m; task t; endtask : u function f; endfunction : g endmodule
interface i; logic a; modport p(input a), q(output a); modport r(inout a, import f); function int f(); return 5; endfunction endinterface module s(i.p x); initial #1 $display(x.a); endmodule module t(i.q x); assign x.a = 1; endmodule module m; i u(); s v(u); t w(.x(u)); endmodule
interface i; logic a; modport p(input a); endinterface module s(i.p x); initial x.a = 1; endmodule module m; i u(); s v(u); endmodule
interface i; logic a; endinterface module s(i x); initial $display(x.b); endmodule module m; i u(); s v(u); endmodule
interface i; logic a = 1; endinterface module s(interface x); initial #1 $display(x.a); endmodule module m; i u(); s v(u); endmodule
interface i; logic a = 1; endinterface module s(i x[2]); initial #1 $display(x[1].a); endmodule module m; i u[2](); s v(u); endmodule
interface i; logic a = 1; endinterface module s(i x); endmodule module m; s v(); endmodule
interface i; logic a = 1; endinterface module s(i x); endmodule module m; wire w; s v(w); endmodule
interface i(input c); logic a; clocking cb @(posedge c); input a; endclocking endinterface module m; reg c = 0; i u(c); initial begin #1 u.a = 1; #1 c = 1; #1 $display(u.a); end endmodule
module s(a, b); input a; output [1:0] b; reg [1:0] b; wire a; initial b = 2; endmodule module m; wire [1:0] w; s u(1'b1, w); initial #1 $display(w); endmodule
module s(.x(a), .y({b, c})); input a, b, c; initial #1 $display(a, b, c); endmodule module m; s u(.x(1'b1), .y(2'b10)); endmodule
module s(a[1:0], a[3:2]); input [3:0] a; initial #1 $display("%b", a); endmodule module m; s u(2'b10, 2'b01); endmodule
module s(input a, b, output reg c = 1, inout d); endmodule module m; wire x; s u(1, , x); s v(.a(1), .c(), .b(x), .d); wire d; endmodule
module s(input a); endmodule module m; s u(1, 2); s v(.q(1)); s w(.a(1), .a(2)); endmodule
module s(input a); endmodule module m; s u(.a(1), 2); endmodule
module s(input [3:0] a, output [3:0] b); assign b = a; endmodule module m; reg [7:0] x = 8'h5a; wire [7:0] y; s u[1:0](x, y); initial #1 $display("%h", y); endmodule
module s(input [3:0] a); endmodule module m; reg [6:0] x; s u[1:0](x); endmodule
module s #(parameter A = 1, B = 2)(); initial $display(A, B); endmodule module m; s #(3) u(); s #(.B(5)) v(); s #(, 4) w(); s #() x(); endmodule
module s #(parameter A = 1)(); initial $display(A); endmodule module m; s #(1, 2) u(); endmodule
module s #(parameter A = 1)(); initial $display(A); endmodule module m; s #(.C(2)) u(); endmodule
module s #(localparam A = 1)(); initial $display(A); endmodule module m; s #(.A(2)) u(); endmodule
module s #(parameter int A)(); initial $display(A); endmodule module m; s u(); endmodule
module s #(type T = int)(); T x = 5; initial $display($bits(x)); endmodule module m; s #(byte) u(); s #(.T(logic [2:0])) v(); s #(5) w(); endmodule
module s; parameter A = 1; initial $display(A); endmodule module m; defparam u.A = 7; s u(); defparam nosuch.A = 1; endmodule
module m; m2 u(); endmodule module m2; m u(); endmodule
module m; nosuch u(); endmodule
module m; s u(); endmodule macromodule s; initial $display("mac"); endmodule
class c; int x; protected int y; local int z; static int n; function int gy(); return y; endfunction endclass module m; c o = new; initial $display(o.y); endmodule
class c; local int z; endclass class d extends c; function int f(); return z; endfunction endclass module m; endmodule
class c; int x = 3; endclass class d extends c; int x = 4; function void p(); $display(x, this.x, super.x); endfunction endclass module m; d o = new; initial o.p(); endmodule
class c; function new(int a); $display("c%0d", a); endfunction endclass class d extends c; function new(); super.new(5); $display("d"); endfunction endclass module m; d o; initial o = new; endmodule
class c; function new(int a); $display("c%0d", a); endfunction endclass class d extends c(7); endclass module m; d o; initial o = new; endmodule
class c; function new(int a); endfunction endclass class d extends c; endclass module m; d o; initial o = new; endmodule
class c; function new(int a); endfunction endclass class d extends c(7); function new(); super.new(1); endfunction endclass module m; endmodule
class c; virtual function int f(); return 1; endfunction endclass class d extends c; virtual function int f(); return 2; endfunction endclass module m; c o; d p; initial begin p = new; o = p; $display(o.f()); $display($cast(p, o)); o = new; $display(o.f(), $cast(p, o)); end endmodule
virtual class c; pure virtual function int f(); endclass class d extends c; endclass module m; c o; initial o = new; endmodule
virtual class c; pure virtual function int f(int a); endclass class d extends c; virtual function int f(int a); return a; endfunction endclass module m; c o; d p = new; initial begin o = p; $display(o.f(4)); end endmodule
class c; virtual function int f(int a); return 1; endfunction endclass class d extends c; virtual function int f(byte a); return 2; endfunction endclass module m; endmodule
class c; virtual function int f(); return 1; endfunction endclass class d extends c; virtual function byte f(); return 2; endfunction endclass module m; endmodule
class c; virtual function int f(); return 1; endfunction endclass class d extends c; virtual task f(); endtask endclass module m; endmodule
class c; virtual function int f(); return 1; endfunction endclass class d extends c; virtual function int f(int a); return 2; endfunction endclass module m; endmodule
class c; extern function int f(int a); extern task t(); int x = 2; endclass function int c::f(int a); return a + x; endfunction task c::t(); #1 $display("t"); endtask module m; c o = new; initial begin $display(o.f(4)); o.t(); end endmodule
class c; extern function int f(int a); endclass module m; endmodule
class c; endclass function int c::f(int a); return a; endfunction module m; endmodule
module m; int n; endmodule function int n::f(int a); return a; endfunction
class c; static int n = 5; static function int g(); return n; endfunction int k; static function int h(); return k; endfunction endclass module m; endmodule
class c; static int n = 5; static function int g(); return n++; endfunction endclass module m; initial begin $display(c::g(), c::n); c::n = 9; $display(c::g()); end endmodule
class c; const int k = 5; const int j; function new(); j = 3; endfunction endclass module m; c o = new; initial begin $display(o.k, o.j); end endmodule
class c; typedef enum {A, B} e; e x = B; localparam P = 7; endclass module m; c o = new; c::e y; initial begin y = c::A; $display(o.x, y, c::P); $display(o.x.name()); end endmodule
class c; int q[$]; int a[3]; string s; int m[string]; endclass module m; c o = new; initial begin o.q.push_back(3); o.a[1] = 4; o.s = "hi"; o.m["x"] = 7; $display("%p %p %s %p", o.q, o.a, o.s, o.m); $display(o.q.size, o.s.len()); end endmodule
class c; c next; int v; function new(int v); this.v = v; endfunction endclass module m; c h, t; initial begin h = new(1); h.next = new(2); h.next.next = new(3); for (t = h; t != null; t = t.next) $display(t.v); t.v = 1; end endmodule
class c; int v; endclass module m; c a, b; initial begin a = new; a.v = 5; b = new a; b.v = 6; $display(a.v, b.v, a == b, a === a, a != null); if (a) $display("y"); if (!a) $display("n"); end endmodule
class c; int v; endclass module m; c a[2], q[$]; initial begin a[0] = new; a[0].v = 5; q.push_back(a[0]); q[0].v++; $display(a[0].v, a[1] == null); $display(q[0].v); end endmodule
class c; int v; endclass module m; c a; initial begin a.v = 5; end endmodule
class c; task t(); #5 $display("t%0t", $time); endtask endclass module m; c a = new; initial fork a.t(); #1 a.t(); join endmodule
class c; event e; int x; endclass module m; c a = new; initial begin @(a.e) $display("e"); end initial #1 -> a.e; initial begin @(a.x) $display("x"); end initial #2 a.x = 1; endmodule
class c; rand int x; randc bit [1:0] y; constraint k { x > 5; } endclass module m; c a = new; int r; initial begin r = a.randomize(); end endmodule
class c #(type T = int); T x; function T get(); return x; endfunction endclass module m; c #(string) a = new; c b = new; initial begin a.x = "q"; b.x = 5; $display(a.get(), b.get()); end endmodule
class c #(int N = 2); int x[N]; endclass module m; c #(5) a = new; c #(.N(3)) b = new; initial $display($size(a.x), $size(b.x)); endmodule
class c #(int N = 2); int x; endclass class d #(int M = 3) extends c #(M + 1); function int f(); return N; endfunction endclass module m; d a = new; initial $display(a.f()); endmodule
interface class ic; pure virtual function int f(); endclass class c implements ic; virtual function int f(); return 1; endfunction endclass module m; endmodule
class c; endclass : d module m; endmodule
class c; int x; endclass module m; c a = new; initial $display(a.nosuch); endmodule
class c; int x; endclass module m; c a = new; initial a.nosuch(); endmodule
class c; int x; endclass module m; initial $display(c::x); endmodule
class c; int x; endclass module m; initial $display(c::nosuch); endmodule
class c; int x; endclass module m; c a; initial a = 5; endmodule
class c; endclass class d; endclass module m; c a; d b; initial a = b; endmodule
class c; endclass module m; c a = new(5); endmodule
class c; endclass module m; int a = new; endmodule
class c extends nosuch; endclass module m; endmodule
class c; function void f(); this = null; endfunction endclass module m; endmodule
module m; initial $display(this); endmodule
module m; initial super.f(); endmodule
class c; function void f(); super.f(); endfunction endclass module m; endmodule
class c; function automatic void f(); endfunction static task s(); endtask automatic int x; var int y; endclass module m; endmodule
class c; class d; int x = 4; endclass d o = new; endclass module m; c a = new; initial $display(a.o.x); endmodule
class c; int x; endclass module m; c a = new; initial begin a.x <= 5; #1 $display(a.x); force a.x = 3; end endmodule
class c; int x; function int f(int k = 3); return k; endfunction endclass module m; c a = new; initial begin $display(a.f(), a.f(4), a.f(.k(5))); void'(a.f()); a.f(); end endmodule
class c; static function c get(); c r = new; return r; endfunction function int v(); return 8; endfunction c n; function c me(); return this; endfunction endclass module m; initial $display(c::get().v()); initial #1 $display(c::get().me().v()); endmodule
typedef class d; class c; d x; endclass class d; int v = 3; endclass module m; c a = new; initial begin a.x = new; $display(a.x.v); end endmodule
class c; string n = "a"; function string s(); return {n, "!"}; endfunction endclass module m; c a = new; initial begin $display(a.s()); $display("%s", a.s()); $display("%p", a); end endmodule
module m; reg c = 0, a = 0, b = 0; always #5 c = ~c; property p; @(posedge c) a |-> ##1 b; endproperty assert property (p) else $error("p"); initial begin #12 a = 1; #10 a = 0; #30 $finish; end endmodule
module m; reg c = 0, a = 1, b = 0; always #5 c = ~c; assert property (@(posedge c) disable iff (b) a |=> a) $display("pass"); cover property (@(posedge c) a ##[1:2] a); assume property (@(posedge c) a); initial #30 $finish; endmodule
module m; reg c = 0, a = 1, b = 0; always #5 c = ~c; sequence s(x, y = 1); x ##y x; endsequence assert property (@(posedge c) s(a)) ; assert property (@(posedge c) s(.x(a), .y(2))) ; initial #30 $finish; endmodule
module m; reg c = 0, a = 1, b = 0; always #5 c = ~c; assert property (@(posedge c) a[*2] ##1 a) ; assert property (@(posedge c) a[*1:3] |-> b) else $display("f"); assert property (@(posedge c) b[->1] |-> a); assert property (@(posedge c) b[=1] ##1 a); initial #30 $finish; endmodule
module m; reg c = 0, a = 1, b = 0; always #5 c = ~c; assert property (@(posedge c) not b); assert property (@(posedge c) a and a); assert property (@(posedge c) a or b); assert property (@(posedge c) a intersect a); assert property (@(posedge c) a throughout a); assert property (@(posedge c) a within a); assert property (@(posedge c) first_match(a)); initial #30 $finish; endmodule
module m; reg c = 0, a = 1, b = 0; always #5 c = ~c; assert property (@(posedge c) if (a) a else b); assert property (@(posedge c) a until b); assert property (@(posedge c) s_eventually a); assert property (@(posedge c) nexttime a); assert property (@(posedge c) always a); assert property (@(posedge c) a implies a); assert property (@(posedge c) strong(a)); initial #30 $finish; endmodule
module m; reg c = 0; reg [3:0] n = 0; always #5 c = ~c; always @(posedge c) n <= n + 1; assert property (@(posedge c) $past(n) == n - 1 || n == 0); assert property (@(posedge c) $rose(n[0]) || $fell(n[0]) || $stable(n[0]) || $changed(n)); always @(posedge c) $display($past(n, 2), $rose(n[0]), $sampled(n)); initial #40 $finish; endmodule
module m; reg c = 0; reg [3:0] n = 0; always @(posedge c) $display($past(n, 1, 1'b1, @(posedge c))); always @(posedge c) $display($past(n, , n[0])); always #5 c = ~c; initial #20 $finish; endmodule
module m; reg [3:0] n = 0; initial $display($past(n)); endmodule
module m; reg c = 0, a = 0; always #5 c = ~c; default clocking cb @(posedge c); endclocking default disable iff (a); assert property (c |-> ##1 !a); initial begin ##2 $display("%0t", $time); $finish; end endmodule
module m; initial ##2 $display("x"); endmodule
module m; reg c = 0, a = 1; always #5 c = ~c; clocking cb @(posedge c); default input #1 output #2; input a; output d = b; inout e; endclocking reg b, e; initial #1 $display(cb.a); initial begin @(cb) $display("%0t", $time); $finish; end endmodule
module m; reg a = 1; assert property (a); endmodule
module m; reg c = 0, d = 0, a = 1; assert property (@(posedge c) a ##1 @(posedge d) a); endmodule
module m; reg c = 0, a = 1; property p(x); int v; @(posedge c) (x, v = 1) |-> v == 1; endproperty assert property (p(a)); assert property (nosuch); initial #1 c = 1; endmodule
module m; reg c = 0, a = 1; always #5 c = ~c; always @(posedge c) assert property (a); initial begin assert property (@(posedge c) a); #30 $finish; end endmodule
module m; reg c = 0, a = 1; restrict property (@(posedge c) a); cover sequence (@(posedge c) a); expect (@(posedge c) a); endmodule
module m; reg a = 1; assert final (a); assert #0 (a); a1: assert #0 (a == 0) else $display("a1"); always_comb begin a2: assert #0 (a == 0) else $display("a2"); end endmodule
module m; initial begin $assertoff; assert (0); $asserton; assert (0) else $display("on"); $assertkill; $assertcontrol(3); $assertoff(0, m); end endmodule
module m; covergroup g; coverpoint a; endgroup reg a; endmodule
module m; checker k; endchecker endmodule
config cfg; design m; default liblist work; endconfig module m; endmodule
module m; initial begin randomize(); end int x; initial begin if (std::randomize(x)) $display("r"); if (std::randomize(x) with {x > 5;}) ; end endmodule
module m; int x; const int k = 3; initial begin x = k; void'(std::randomize(k)); end endmodule
module m; function int f(int a); return a; endfunction initial begin f(1); end endmodule
module m; int a; initial begin a; end endmodule
module m; int a; initial begin a.b = 1; end endmodule
module m; int a; initial begin a[1][2] = 1; end endmodule
module m; int a; initial begin a = ; a = 1; end endmodule
module m; wire w; initial w = 1; endmodule
module m; reg r; assign r = 1; assign r = 0; endmodule
module m; reg r; assign r = 1; initial r = 0; endmodule
module m; logic r; always_comb r = 1; always_comb r = 0; endmodule
module m; logic r, c; always_ff @(posedge c) r <= 1; initial r = 0; endmodule
module m; logic r, c; always_ff r <= 1; always_comb begin #1 r = 0; end endmodule
module m; logic r, c = 1, e = 1; always_latch if (e) r = c; initial #1 $display(r); endmodule
module m; const int k = 3; initial k = 4; endmodule
module m; parameter P = 3; initial P = 4; endmodule
module m; initial 5 = 4; endmodule
module m; int a; initial a + 1 = 4; endmodule
module m; int a, b; initial begin {a, b} = 5; {a, 1'b1} = 5; end endmodule
module m; function int f(output int a); a = 1; return 1; endfunction int x; initial begin x = f(5); end endmodule
module m; function int f(ref int a); return 1; endfunction int x; initial begin x = f(5); end endmodule
module m; function automatic int f(ref int a); a++; return a; endfunction int x[2]; int q[$] = '{4}; initial begin $display(f(x[1])); $display(f(q[0])); $display(x[1], q[0]); end endmodule
module m; function automatic int f(ref logic [3:0] a); return 1; endfunction int x; initial $display(f(x)); endmodule
module m; function automatic int f(ref logic [3:0] a); return 1; endfunction wire [3:0] x; initial $display(f(x)); endmodule
module m; function automatic int f(ref logic a); return 1; endfunction reg [3:0] x; initial $display(f(x[1])); endmodule
module m; task automatic t(ref int a); fork begin #1 a = 5; end join_none endtask int x; initial begin t(x); #2 $display(x); end endmodule
module m; task automatic t(input int a); fork begin #1 $display(a); end join_none endtask initial begin t(4); #2 ; end endmodule
module m; initial begin int k; for (int i = 0; i < 3; i++) fork automatic int j = i; begin #1 $display(j); end join_none wait fork; end endmodule
module m; initial begin automatic int i = 5; static int s = 6; var int v = 7; $display(i, s, v); end endmodule
module m; int i; begin int i; end endmodule
module m; initial begin int i; int i; end endmodule
module m; int i = j; int j = 4; endmodule
module m; typedef int t; t t; endmodule
module m; typedef nosuch t; t x; endmodule
module m; nosuch x; endmodule
module m; import p::*; endmodule package p; endpackage
module m; import p::x; endmodule
package p; int x = 4; function int f(); return x; endfunction endpackage module m; import p::x; import p::nosuch; initial $display(x, p::f()); endmodule
package p; int x = 4; endpackage package q; int x = 5; endpackage module m; import p::*; import q::*; initial $display(x); endmodule
package p; int x = 4; endpackage package q; import p::*; export p::*; export *::*; endpackage module m; import q::x; initial $display(x); endmodule
package p; initial $display(1); endpackage module m; endmodule
package p; task t; #1 $display("t"); endtask typedef enum {A, B} e; parameter P = 2; endpackage module m; initial begin p::t; $display(p::B, p::P); end p::e x = p::B; endmodule
package automatic p; function int f(); int k; k++; return k; endfunction endpackage : p module m; initial $display(p::f(), p::f()); endmodule
module m; reg d = 0; wire a, b, c; assign (strong1, highz0) a = d; assign (highz1, strong0) b = d; pullup (b); assign (highz1, strong0) c = d; and (highz1, strong0) g(e, d, d); wire f; assign (strong1, highz0) f = d; assign (weak1, weak0) f = 1'b1; initial begin #1 $display("%b %b %b %b %b", a, b, c, e, f); d = 1; #1 $display("%b %b %b %b %b", a, b, c, e, f); d = 1'bx; #1 $display("%b %b %b %b %b", a, b, c, e, f); $display("%v %v %v %v %v", a, b, c, e, f); $display(a === 1'bz); end endmodule
module m; int a, b; initial begin $display($sscanf("10-20", "%d-%d", a, b), a, b); $display($sscanf("5x7", "%dx%d", a, b), a, b); $display($sscanf("x7", "%d%d", a, b), a, b); $display($sscanf("1_0+3", "%d%d", a, b), a, b); $display($sscanf("-5", "%d", a), a); end real r, s; initial #1 begin $display($sscanf("1.5-2.5e-1", "%f%f", r, s), r, s); $display($sscanf("1.2.3", "%f%f", r, s), r, s); $display($sscanf("3ex", "%fex", r), r); $display($sscanf("-e", "%f", r), r); end endmodule
module m; int v = 3; reg [2:0] w; for (genvar i = 0; i < $bits(w); i++) initial $display("a%0d", i); for (genvar i = 0; i < $size(w); i++) initial $display("b%0d", i); for (genvar i = $left(w); i > 0; i--) initial $display("c%0d", i); endmodule
module m; int v = 3; for (genvar i = v; i < 4; i++) initial $display("a%0d", i); endmodule
module m; int v = 3; for (genvar i = 0; i < 4; i += v) initial $display("a%0d", i); endmodule
module m; function int f(int n); return n + 1; endfunction for (genvar i = 0; i < f(2); i++) initial $display("a%0d", i); endmodule
module m; localparam string U = "ab"; localparam V = {U, "c"}, W = U, X = 1 ? U : "z", Y = {2{U}}; localparam real R = 1.5; localparam S = R; initial begin $display(V, W, X, Y, S); end endmodule
module m; localparam V = {"ab", "c"}; initial $display(V, "%0d", $bits(V)); endmodule
module s #(parameter A = "x")(); initial begin $display(A); $display($bits(A)); end endmodule module m; localparam string U = "abc"; s #(U) u(); s #({U, "d"}) v(); s #("qq") w(); endmodule
interface i; logic a; modport r(inout a, import f, import function int g(int x)); function int f(); return 5; endfunction function int g(int x); return x; endfunction endinterface module s(i.r x); initial #1 $display(x.f(), x.g(4)); endmodule module m; i u(); s v(u); endmodule
interface i; logic a; modport r(import nosuch); endinterface module m; endmodule
class c; int x; function void f(); this = null; this.x = 4; endfunction endclass module m; endmodule
module m; reg [99:0] d = {50{2'b10}}; wire [99:0] a, b; wire [3:0] c, e; reg [3:0] f = 4'b10xz; assign (strong1, highz0) a = d; assign (highz1, strong0) b = d; assign (strong1, highz0) c = f; assign (highz1, strong0) e = f; initial #1 $display("%b %b %b %b", a, b, c, e); endmodule
module m; wire [3:0] a, b; assign b = 4'b10xz; assign (strong1, highz0) a = b; assign (weak1, weak0) a = 4'b0000; wire (highz1, strong0) #2 c = b[3]; initial #3 $display("%b %b", a, c); endmodule
module m; integer a, b, c, d; real r, q; string s; int n; initial begin n = $sscanf("7_5 z x1", "%d %d %d %d", a, b, c, d); $display(n, a, , b, , c, , d); n = $sscanf("12.5kHz", "%f%s", r, s); $display(n, r, s); n = $sscanf("+", "%d", a); $display(n); n = $sscanf("-.5 .", "%f%f", r, q); $display(n, r); n = $sscanf("1234", "%2d%d", a, b); $display(n, a, b); end endmodule
module m; reg [3:0] v; logic [7:0] w [2:0]; localparam int P = 2; function automatic int f(int x); int y; y = x + 1; return y; endfunction generate for (genvar i = 0; i < $bits(v); i++) begin wire a; end for (genvar i = $left(v); i >= $size(w); i--) begin wire b; end for (genvar i = 0; i < f(P); i += P) begin initial #i $display("%m"); end endgenerate endmodule
interface b #(parameter N = 3) (); logic [N-1:0] d; endinterface module s(b p); generate for (genvar i = 0; i < p.N; i++) begin initial #i $display("%m"); end for (genvar i = 0; i < $bits(p.d); i++) begin initial #(9+i) $display("%m"); end endgenerate endmodule module m; b #(2) u(); s x(u); endmodule
package p; int v = 3; parameter struct packed { logic [3:0] n; } S = '{n: 2}; localparam int A[2] = '{1, 2}; endpackage module m; import p::*; generate for (genvar i = 0; i < S.n; i++) begin initial #i $display("%m"); end for (genvar i = 0; i < A[1]; i++) begin initial #(5+i) $display("%m"); end endgenerate endmodule
module m; event e; initial $display($typename(e)); endmodule
module m; initial $display($typename(event)); endmodule
module m; chandle c; string s; initial $display($typename(c), $typename(s), $typename(real), $typename(chandle)); endmodule
class c; endclass module m; c o; mailbox b; initial $display($typename(o), $typename(b)); endmodule
module m; initial $display($typename(void)); endmodule
module m; process p; endmodule
module s #(parameter V = "a") (); initial #1 $display("%s", V, $bits(V)); endmodule module m; localparam string U = "abc"; localparam W = U; localparam X = 1 ? U : "z"; localparam Y = {2{U}}; s #(U) a(); s #({U, "d"}) b(); s #("xyz") c(); initial $display(W.len(), X.len(), Y.len()); endmodule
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

# The column of a message at run time depends on the options of the build

n=1000
while IFS= read -r line; do
  n=$((n + 1))
  printf '%s\n' "$line"
  printf 'exit %s\n' "$(cat r/$n.sv.rc)"
  grep -v -a 'debug: ' r/$n.sv.msg | head -n 12 \
    | sed -e 's/^[^ ]*[.]sv:/  :/' \
          -e 's/^  :1:[0-9]*: fatal: \([0-9(]\)/  fatal: \1/' \
          -e 's/^  :1:[0-9]*: \(note: .* simulation finished as\)/  \1/' || true
done < c.txt > out.txt

diff -u $TESTDIR/regress/gold/syntax9.txt out.txt
