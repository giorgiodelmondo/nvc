set -e

# The first message for each of these wrong files, one per line

n=0
while IFS= read -r line; do
    n=$((n + 1))
    printf '%s\n' "$line" > bad.sv
    rc=0
    nvc --std=2008 --messages=compact -a bad.sv 2> err.txt || rc=$?
    if [ $rc -ne 1 ]; then
        echo "line $n: exit code $rc" >&2
        cat err.txt >&2
        exit 1
    fi
    printf '%s: ' $n
    grep -m1 ': error: ' err.txt | tr -d '\r' | cut -c1-120
done > out.txt <<'EOF'
module m; enum {A[-1]} e; endmodule
module m; enum {A[70000]} e; endmodule
module m; int q[$]; initial q.foo(); endmodule
module m; int a[3]; initial $display(a.size()); initial a.push_back(1); endmodule
module m; int q[$]; initial q.reverse() with (item); endmodule
module m; int q[$]; int r[$]; initial r = q.find(); endmodule
module m; initial #1.5xs $display; endmodule
module m; initial #99999999999999999999s $display; endmodule
module m; wire (small0, strong1) w = 1; endmodule
module m; wire (strong0) w = 1; endmodule
module m; trireg (small) t; wire (large) w; endmodule
module m; vectored wire w; endmodule
module m; wire vectored w; endmodule
module m; struct {int a, b;} s; initial s = '{c: 1}; endmodule
module m; initial disable nothere; endmodule
module m; initial disable m.a.b; initial begin : a end endmodule
module m; int x; initial disable x; endmodule
module m; initial break; endmodule
module m; initial return; endmodule
module m; function int f; fork return 1; join_none endfunction endmodule
module m; function int f; #1; endfunction endmodule
module m; automatic int x; endmodule
module m; initial begin static int x = y; end endmodule
module m; import "DPI-C" pure task t; endmodule
module m; import "DPI-C" function int \a+b (); endmodule
module m; localparam P; endmodule
module m; localparam type T; endmodule
module m; class c; static function new(); endfunction endclass endmodule
module m; class c; virtual function new(); endfunction endclass endmodule
module m; class c; pure virtual function int f(); endclass endmodule
module m; class c; int x; endclass initial c::x = 1; endmodule
module m; class c; function int f(); return super.f(); endfunction endclass endmodule
module m; class c extends d; endclass endmodule
module m; int d; class c extends d; endclass endmodule
module m; class c; covergroup g; endgroup int x; endclass endmodule
module m; interface class ic; endclass endmodule
module m; class c; int x; endclass c o = new(5); endmodule
module m; class c; extern function int f(); endclass endmodule
module m; class c; extern function int f(); endclass function int c::g(); endfunction endmodule
module m; specify (a => b) = (1,2,3,4); endspecify endmodule
module m(input a, output b); specify (a => b) = (1,2,3,4); endspecify endmodule
module m(input a, output b); specify $skew(a, b); endspecify endmodule
module m(input a, output b); specify garbage; endspecify endmodule
primitive p(output q, input a); table 0 : 2; endtable endprimitive
primitive p(output q, input a); table 0 : 0; (0x : 1; endtable endprimitive
primitive p(q, a); wire x; output q; input a; table 0 : 0; endtable endprimitive
primitive p(output reg q, input a); table (01) : ? : 0 endtable endprimitive
module m; property p; @(posedge clk) a |-> b; endproperty assert property (p) else endmodule
module m; bit clk, a; assert property (@(posedge clk) a |-> ##[1:$] ); endmodule
module m; bit clk, a; assert property (@(posedge clk) disable iff () a); endmodule
module m; clocking cb @(posedge c); input x; output #1 y; garbage endclocking endmodule
module m; let f(x) = ; endmodule
module m; let f x = 1; endmodule
module m; wire a; tranif1 t(a, a); endmodule
module m; wire a, b, c; nmos (a, b); endmodule
module m; wire a; and (a); endmodule
module m; wire [3:0] a; and g[3:0] (a, a, a) ; and #(1,2,3,4) g2(a[0], a[1]); endmodule
module m; generate if (1) begin : x end : y endgenerate endmodule
module m; generate begin end : y endgenerate endmodule
module m; interface i; endinterface modport q(input a); endmodule
interface i; logic a; modport q(export f); modport r(foo a); endinterface
module m; bind m sub s() endmodule
`timescale 1ns/1us
`timescale 3ns/1ns
`timescale foo
module m; initial $display("%d", 4'd); endmodule
module m; initial $display(8'hzz_g); endmodule
module m; initial $display("abc); endmodule
module m; initial x = {}; endmodule
module m; initial begin case (1) endcase end endmodule
module m; initial begin casez (1) default: ; default: ; endcase end endmodule
module m; initial foreach (x[i]) ; endmodule
module m; initial for (int i; i < 3; ) ; endmodule
module m; initial assign 1 = 2; endmodule
module m; initial force 1 = 2; endmodule
module m; initial void'(1); endmodule
module m; initial int'(1) = 2; endmodule
module m; initial begin 1++; end endmodule
module m; initial $cast(1, 2); endmodule
module m; initial {<<{a}} = 1; endmodule
module m; typedef foo; foo x; endmodule
module m; foo::bar x; endmodule
module m; import foo::*; endmodule
module m; import foo; endmodule
package p; int x; endpackage module m; initial p::y = 1; import p::z; endmodule
module m; function f; endfunction : g endmodule
module m; task t; endtask : g endmodule
module m; endmodule : n
module m; initial begin : a end : b endmodule
module m; genvar i; for (i = 0; i < 3; j++) begin end endmodule
module m; genvar i; for (i = 0; ; i++) begin end endmodule
module m; if (x) begin end endmodule
module m; wire w; initial w = 1; endmodule
module m; int a; int a; endmodule
module m(a, b); input a; output c; endmodule
module m(input a, a); endmodule
module m(.a(b)); endmodule
module m(input int a[], output foo b); endmodule
module m; (* a = *) wire w; endmodule
module m; (* a wire w; endmodule
module m; always_comb begin #1; end always_ff @(posedge c) @(posedge d); endmodule
module m; always_latch x = 1; int x; always_comb x = 2; endmodule
module m; always ; endmodule
module m; string s; initial s = s + 1; initial s[0:1] = "a"; endmodule
module m; real r; initial r[0] = 1; initial $display(r % 2, r & 1, ~r, r << 1); endmodule
module m; event e; initial e = 1; initial -> 5; initial @(e.x); endmodule
module m; chandle c; initial c = 1; initial $display(c + 1); endmodule
module m; const int c = 1; initial c = 2; parameter p = 1; initial p = 2; endmodule
module m; initial begin int x; end int y = x; endmodule
module m; mailbox m1; initial m1.foo(1); semaphore s; initial s.put(1, 2, 3); endmodule
module m; timeunit 1ns / 1ps; int x; timeunit 1ps; endmodule
module m; nettype real rn; rn x; interconnect y; endmodule
module m; checker c; endchecker endmodule
module m; initial wait_order (a, b); endmodule
module m; initial randcase 1: ; endcase initial randsequence(x) x: y; endsequence endmodule
config c; design m; endconfig
module m; wire w = 1 ? : 2; endmodule
module m; wire w = (1; endmodule
module m; initial if (1 begin end endmodule
module m; initial begin
module
endmodule
module m; endmodule endmodule
EOF

diff -u $TESTDIR/regress/gold/syntax4.txt out.txt
