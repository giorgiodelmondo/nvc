// Interfaces, classes, containers and strings with their results
interface bus_if #(parameter W = 8)(input logic clk); logic [W-1:0] data; logic valid; modport m(output data, valid, input clk); modport s(input data, valid, clk); 
  function automatic logic [W-1:0] inv(); return ~data; endfunction task send(input logic [W-1:0] d); @(posedge clk) data <= d; valid <= 1; endtask endinterface
module slv #(parameter type T = logic [7:0], parameter int N = 2)(bus_if.s b, output T q); always_ff @(posedge b.clk) if (b.valid) q <= T'(b.data + N); endmodule
module syntax2; int errors = 0; task chk(int n, logic ok); if (ok !== 1) begin errors++; $display("FAILED %0d", n); end endtask
  bit clk = 0; bus_if #(.W(12)) bi(clk); logic [11:0] q; slv #(.T(logic [11:0]), .N(3)) sl(.b(bi), .q(q));
  typedef enum {RED, GREEN = 5, BLUE} col_t; typedef struct packed {logic [3:0] hi, lo;} pk_t; typedef union packed {pk_t p; logic [7:0] raw;} un_t; typedef struct {string s; int q[$]; real r;} rec_t;
  class animal; protected string name; static int count; rand bit [3:0] w; constraint c {w > 3; w < 9;} function new(string n = "x"); name = n; count++; endfunction virtual function string say(); return {name, "?"}; endfunction function string nm(); return name; endfunction endclass
  class dog extends animal; function new(); super.new("dog"); endfunction virtual function string say(); return {super.say(), "woof"}; endfunction endclass
  class stack; typedef string T; int D = 2; T items[$]; function void push(T x); if (items.size() < D) items.push_back(x); endfunction function T pop(); return items.pop_back(); endfunction endclass
  mailbox #(int) mb = new(2); semaphore sem = new(1); col_t c; un_t u; rec_t r, r2; int aa[string]; int fa[4] = '{4, 1, 3, 2}; int dq[$]; int md[2][3]; string s; animal an; dog dg; stack st; bit [7:0] by[]; real rl; logic [31:0] w32; int res[$]; event e1; int sum;
  function automatic int fact(int n); return n <= 1 ? 1 : n * fact(n - 1); endfunction
  function void outs(output int a, inout int b, input int x = 9); a = b + x; b = b * 2; endfunction
  generate if (1) begin : g1 localparam P = 7; wire [2:0] z = P; end else begin : g1 localparam P = 9; end case (3) 1, 2: begin : g2 int k = 1; end default: begin : g2 int k = 5; end endcase endgenerate
  always #5 clk = ~clk;
  initial begin int a, b; 
    bi.send(12'h123); @(negedge clk) chk(1, bi.data == 12'h123 && bi.inv() == 12'hedc); @(negedge clk) chk(2, q == 12'h126);
    c = c.first(); c = c.next(); chk(3, c == GREEN && c.name() == "GREEN" && c.num() == 3 && c.last() == BLUE); chk(4, $cast(c, 6) == 1 && c == BLUE); chk(5, $cast(c, 3) == 0);
    u.raw = 8'ha5; chk(6, u.p.hi == 10 && u.p.lo == 5); r.s = "abc"; r.q = '{1, 2}; r.r = 1.5; r2 = r; r2.q.push_back(3); chk(7, r.q.size() == 2 && r2.q.size() == 3 && r2.s == "abc" && r2.r == 1.5);
    aa["x"] = 1; aa["y"] = 2; sum = 0; foreach (aa[k]) sum += aa[k]; chk(8, sum == 3 && aa.exists("x") && !aa.exists("z") && aa.num() == 2); void'(aa.first(s)); chk(9, s == "x"); aa.delete("x"); chk(10, aa.size() == 1);
    fa.sort(); chk(11, fa[0] == 1 && fa[3] == 4); fa.rsort(); chk(12, fa[0] == 4); res = fa.find with (item > 2); chk(13, res.size() == 2); res = fa.find_first_index(x) with (x == 1); chk(14, res[0] == 3);  chk(16, fa.product() == 24 && fa.xor() == 4);
    dq = {fa[0:1], 9}; dq.insert(1, 7); chk(17, dq.size() == 4 && dq[1] == 7 && dq[3] == 9); dq.delete(0); chk(18, dq.pop_front() == 7 && dq[$] == 9); dq = dq[1:$]; chk(19, dq.size() == 1); md = '{'{1, 2, 3}, '{3{7}}}; chk(20, md[1][2] == 7 && $size(md, 2) == 3 && $dimensions(md) == 3);
    s = "Hello"; chk(21, s.len() == 5 && s.toupper() == "HELLO" && s.substr(1, 3) == "ell" && s.getc(0) == "H"); s.putc(0, "J"); chk(22, s == "Jello" && s.compare("Jello") == 0 && s < "Kello"); s = "42"; chk(23, s.atoi() == 42); s.itoa(77); chk(24, s == "77"); s.hextoa(255); chk(25, s == "ff"); s = $sformatf("%05d|%-5s|%h|%b|%e|%c|%m", 42, "ab", 8'h3c, 3'b101, 1.5, "z"); chk(26, s == "00042|ab   |3c|101|1.500000e+00|z|syntax2");
    an = new("cat"); dg = new; chk(27, an.say() == "cat?" && dg.say() == "dog?woof"); an = dg; chk(28, an.say() == "dog?woof" && animal::count == 2); chk(29, $cast(dg, an)); an = new; chk(30, !$cast(dg, an)); 
    st = new; st.push("a"); st.push("b"); st.push("c"); chk(34, st.items.size() == 2 && st.pop() == "b"); chk(35, fact(6) == 720); b = 4; outs(a, b); chk(36, a == 13 && b == 8); outs(.b(b), .a(a), .x(1)); chk(37, a == 9 && b == 16); chk(38, g1.z == 7 && g2.k == 5 && g1.P == 7);
    fork mb.put(5); begin mb.put(6); mb.put(7); end begin #3 mb.get(a); mb.get(b); mb.get(sum); end join chk(39, a == 5 && b == 6 && sum == 7 && mb.num() == 0 && mb.try_get(a) == 0); sem.get(); chk(40, sem.try_get() == 0); fork #2 sem.put(); begin sem.get(1); chk(41, $time % 5 != 9); end join
    by = new[4]; foreach (by[i]) by[i] = i * 3; by = new[6](by); chk(42, by.size() == 6 && by[3] == 9 && by[5] == 0); w32 = {>>{by[0], by[1], by[2], by[3]}}; chk(43, w32 == 32'h00030609); {>>{by[0], by[1]}} = 16'h0102; chk(44, by[1] == 2); w32 = {<<8{32'h01020304}}; chk(45, w32 == 32'h04030201);
    fork begin wait (e1.triggered); sum = 100; end #1 -> e1; join chk(46, sum == 100); rl = 3.7; chk(47, $rtoi(rl) == 3 && int'(rl) == 4 && $itor(3) == 3.0); chk(48, $clog2(9) == 4 && $countones(8'hf1) == 5 && $onehot(8'h10) && $isunknown(4'b1x00)); chk(49, bit'(5) == 1 && byte'(300) == 44 && shortint'(70000) == 4464);
    a = 5; a += 3; a <<= 1; a %= 7; chk(50, a == 2); a = 3; b = a++ + 2; chk(51, a == 4 && b == 5); b = --a; chk(52, a == 3 && b == 3); priority if (a == 3) sum = 1; else sum = 2; chk(53, sum == 1); case (a) inside [1:2]: sum = 5; [3:4], 9: sum = 6; endcase chk(54, sum == 6);
    casez (8'b1010_0011) 8'b11??????: sum = 1; 8'b1?1?_00??: sum = 2; endcase chk(55, sum == 2); for (int i = 0, k = 10; i < k; i++, k--) sum = i; chk(56, sum == 4); begin automatic int z = 5; static int y = 6; chk(57, z + y == 11); end chk(58, $typename(a) == "int"); chk(59, 5 inside {1, [4:6]} && !(7 inside {1, [4:6]})); chk(60, -7 / 2 == -3 && -7 % 3 == -1 && 7 % -3 == 1 && (-8 >>> 1) == -4 && 2 ** 10 == 1024 && 2 ** -1 == 0);
    if (errors == 0) $display("PASSED"); $finish; end
endmodule
