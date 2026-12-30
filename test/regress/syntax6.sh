set -e

# The first message for each of these wrong or unusual pieces of Verilog, one
# per line, and the exit status when they are analysed, elaborated and run

cat > c.txt <<'EOF'
module m; int d[]; initial d.push_back(1); endmodule
module m; int d[]; initial $display(d.exists(1)); endmodule
module m; int q[$]; initial q.delete() with (item); endmodule
module m; int q[$][$]; initial $display(q.sum() with (item.index(2))); endmodule
module m; initial begin static int a; automatic int b; static int c = b; end endmodule
module m; int x; initial std::randomize(x, 5); endmodule
module m; localparam p = 1; initial void'(std::randomize(p)); endmodule
module m; int d[]; int x; initial x = {<<8{d, 5 with [1:2]}}; endmodule
module m; int x; initial x = x::y; endmodule
module m; typedef int t; initial $display(t::y); endmodule
class c; endclass module m; initial $display(c::y); endmodule
class c; int x; endclass module m; initial $display(c::x); endmodule
module m; initial $display($unit::nosuch); endmodule
package p; endpackage module m; initial $display(p::nosuch); endmodule
module m; int a[3]; initial a = '{2{1}, 5}; endmodule
module m; int a[3]; initial a = '{1, 2}; endmodule
module m; int a[3] = '{1, 2, 3, 4}; endmodule
module m; int a[2][2]; initial a = '{'{1, 2}, '{1}}; endmodule
module m; int a[2]; initial a = '{x: 1}; endmodule
module m; int a[2]; initial a = '{0: 1}; endmodule
module m; int a[2]; initial a = '{5: 1, default: 0}; endmodule
module m; struct {int a; int b;} s; initial s = '{a: 1}; endmodule
module m; struct {int a; int b;} s; initial s = '{1, 2, 3}; endmodule
module m; int x; initial x = '{1, 2}; endmodule
module m; logic x; assign x = '{default: 5}; endmodule
module m; task t; endtask initial void'(t()); endmodule
module m; task t; endtask int x; initial x = t(); endmodule
module m; function void f; endfunction int x; initial x = f(); endmodule
module m; function int f; endfunction initial f; endmodule
module m; int x; initial x(); endmodule
module m; int x; initial x.y(); endmodule
module m; wire w; initial w = 1; endmodule
module m; reg r; assign r = 1; assign r = 0; endmodule
module m; string s; initial foreach (s[i, j]) $display(i); endmodule
module m; int x; initial foreach (x[i]) $display(i); endmodule
module m; int a[2]; initial foreach (a[i, j]) $display(i); endmodule
module m; int a[*]; initial foreach (a[i]) $display(i); endmodule
module m; initial foreach (nosuch[i]) $display(i); endmodule
module m; event e; initial e = 1; endmodule
module m; event e; initial $display(e[0]); endmodule
module m; int x; initial -> x; endmodule
module m; event e[2]; initial @(e); endmodule
module m; chandle c; initial @(c) ; endmodule
module m; chandle c; initial c = 5; endmodule
module m(input chandle c); endmodule
module m; semaphore s; initial @(s); endmodule
module m; semaphore s = new; initial s.nosuch(); endmodule
module m; semaphore s = new; initial s.put(1, 2); endmodule
module m; mailbox b = new; initial b.put(); endmodule
module m; mailbox #(int) b = new; string s; initial b.put(s); endmodule
module m; initial $display(m); endmodule
module s; endmodule module m; s u(); initial $display(u); endmodule
module s; endmodule module m; s u(); initial $display(u.x); endmodule
module s(input a); endmodule module m; s u(1, 2); endmodule
module s(input a); endmodule module m; s u(.b(1)); endmodule
module s(input a); endmodule module m; s u(.a(1), .a(1)); endmodule
module s(input a); endmodule module m; s u(.a(1), 2); endmodule
module s(input a); endmodule module m; s u(.*); endmodule
module s(output a); endmodule module m; s u(1); endmodule
module s(output a); endmodule module m; reg r; s u(r + 1); endmodule
module s #(parameter p = 1); endmodule module m; s #(1, 2) u(); endmodule
module s #(parameter p = 1); endmodule module m; s #(.q(1)) u(); endmodule
module s #(parameter p = 1); endmodule module m; int x; s #(x) u(); endmodule
module s #(parameter p); endmodule module m; s u(); endmodule
module s #(parameter type t); endmodule module m; s #(5) u(); endmodule
module s #(parameter p = 1); endmodule module m; s u(); defparam u.q = 1; endmodule
module s #(parameter p = 1); endmodule module m; s u(); defparam v.p = 1; endmodule
module m; s u(); endmodule
module m; m u(); endmodule
module m; int x; int x; endmodule
module m; wire w; reg w; endmodule
module m; initial begin : b end initial begin : b end endmodule
module m(a); input a; input a; endmodule
module m(a); endmodule
module m; input a; endmodule
module m(input [3:0] a); wire [4:0] a; endmodule
module m; and #(1, 2, 3, 4) g(a, b); endmodule
module m; wire a; not g(a); endmodule
module m; wire a; bufif0 g(a, 1); endmodule
module m; wire a; nmos g(a, 1); endmodule
module m; wire a; nmos (strong0, strong1) g(a, 1, 1); endmodule
module m; wire [3:0] a; wire b; not g[1:0](a, b); endmodule
module m; wire [3:0] a; wire b; tran g[1:0](a, b); endmodule
module m; wire a, b; tran g(a, 1'b1); endmodule
module m; wire a, b; pullup g(a, b); endmodule
module m; wire a, b; tranif1 #(1, 2, 3) g(a, b, 1); endmodule
module m; wire a; pulldown (strong1) g(a); endmodule
primitive p(output o, input i); table 0 : 1; endtable endprimitive module m; wire a; p g(a); endmodule
primitive p(output o, input i); table 0 : 2; endtable endprimitive module m; endmodule
primitive p(output o, input i); table 0 0 : 1; endtable endprimitive module m; endmodule
primitive p(output o, input i); table 0 : ? : 1; endtable endprimitive module m; endmodule
primitive p(output reg o, input i); table (01) : 1; endtable endprimitive module m; endmodule
primitive p(output reg o, input i, j); table (01) (10) : ? : 1; endtable endprimitive module m; endmodule
primitive p(input i, output o); table 0 : 1; endtable endprimitive module m; endmodule
primitive p(output o, input i); table endtable endprimitive module m; endmodule
primitive p(output o, input i); initial o = 1; table 0 : 1; endtable endprimitive module m; endmodule
module m; for (genvar i = 0; i < 4; i = 1 - i) begin end endmodule
module m; genvar i; for (i = 0; i < 4; i = i) begin end endmodule
module m; int i; for (i = 0; i < 2; i = i + 1) begin end endmodule
module m; int x; if (x) begin end endmodule
module m; int x; case (x) 1: begin end endcase endmodule
module m; if (1) begin : b end else begin : b end endmodule
module m; generate if (1) begin : b end : c endgenerate endmodule
module m; wire [2:0] w[2]; assign w = 5; endmodule
module m; int a[2], b[3]; initial a = b; endmodule
module m; int a[2]; string b[2]; initial a = b; endmodule
module m; int a[2]; initial a = 5; endmodule
module m; int a[2]; initial $display(a + 1); endmodule
module m; int a[2]; initial if (a) ; endmodule
module m; int q[$]; initial $display(q + 1); endmodule
module m; string s; initial s = s + 1; endmodule
module m; string s; initial s[0:1] = 5; endmodule
module m; real r; initial r[0] = 1; endmodule
module m; real r; initial $display(r % 2.0); endmodule
module m; real r; initial $display(r & 1); endmodule
module m; real r; initial $display({r, 1'b1}); endmodule
module m; real r; initial r <<= 1; endmodule
module m; real r; initial case (r) inside 1: ; endcase endmodule
module m; struct packed {string s;} x; endmodule
module m; struct packed {int a[2];} x; endmodule
module m; union packed {int a; byte b;} x; endmodule
module m; union {int a; string b;} x; endmodule
module m; struct {int a;} x; initial $display(x.b); endmodule
module m; struct {int a;} x; initial x = 5; endmodule
module m; struct {int a;} x; initial $display(x + 1); endmodule
module m; enum {A, B} e; initial e = 5; endmodule
module m; enum bit {A, B, C} e; endmodule
module m; enum {A = 1, B = 1} e; endmodule
module m; enum {A = 1, B, C = 2} e; endmodule
module m; enum real {A} e; endmodule
module m; typedef nosuch t; endmodule
module m; nosuch x; endmodule
module m; int x = nosuch; endmodule
module m; initial nosuch; endmodule
module m; initial $display(nosuch(1)); endmodule
module m; initial $nosuch; endmodule
module m; int x; initial x = $nosuch(1); endmodule
module m; int x; initial x = $clog2; endmodule
module m; int x; initial x = $clog2(1, 2); endmodule
module m; int x; initial x = $bits(); endmodule
module m; initial $display($size(5)); endmodule
module m; int a[2]; initial $display($size(a, 5)); endmodule
module m; int a[2]; initial $display($typename(nosuch)); endmodule
module m; initial $readmemh("x"); endmodule
module m; int x; initial $readmemh("x", x); endmodule
module m; initial $cast(5, 6); endmodule
module m; int x; initial x = 8'd5'(3); endmodule
module m; int x, n; initial x = n'(3); endmodule
module m; int x; initial x = 0'(3); endmodule
module m; int x; initial x = {0{1'b1}}; endmodule
module m; int x; initial x = {-1{1'b1}}; endmodule
module m; int x; initial x = {x{1'b1}}; endmodule
module m; int x; initial x = {5}; endmodule
module m; int x; initial x = 0'h5; endmodule
module m; int x; initial x = 4'h; endmodule
module m; int x; initial x = 4'q5; endmodule
module m; int x; initial x = 2'b12; endmodule
module m; int x; initial x = 'dx1; endmodule
module m; int x; initial x[5:x] = 1; endmodule
module m; int x; initial x[3+:x] = 1; endmodule
module m; int x; initial $display(x[1][2]); endmodule
module m; int x; initial x++ = 5; endmodule
module m; int x; initial 5 = x; endmodule
module m; int x; initial {x, 5} = 1; endmodule
module m; int x; initial x = (x = 5; endmodule
module m; int x; initial x += ; endmodule
module m; int x; always_comb #1 x = 1; endmodule
module m; int x; always_comb x = 1; always_comb x = 2; endmodule
module m; int x; always_ff @(posedge x) begin @(x); end endmodule
module m; always_latch fork join endmodule
module m; final #1; endmodule
module m; function int f; f = 1; return; endfunction endmodule
module m; function void f; return 1; endfunction endmodule
module m; function int f(output int x); endfunction int y; initial y = f(5); endmodule
module m; function int f(ref int x); endfunction int y; initial y = f(5); endmodule
module m; function int f(int x); endfunction int y; initial y = f(); endmodule
module m; function int f(int x); endfunction int y; initial y = f(1, 2); endmodule
module m; function int f(int x); endfunction int y; initial y = f(.y(1)); endmodule
module m; function int f(int x); endfunction int y; initial y = f(.x(1), .x(2)); endmodule
module m; function int f(int x); endfunction int y; initial y = f(.x(1), 2); endmodule
module m; function int f; endfunction : g endmodule
module m; endmodule : n
module m; function int f; endfunction function int f; endfunction endmodule
module m; localparam p = p; endmodule
module m; localparam p; endmodule
module m; int x; localparam p = x; endmodule
module m; function int f; int y; f = y / 0; endfunction localparam p = f(); wire [p:0] w; endmodule
module m; function int f; forever ; endfunction endmodule
module m; wire [1000000000:0] w; endmodule
module m; wire [-1:0][3:0] w; initial $display(w[5]); endmodule
module m; int x; wire [x:0] w; endmodule
module m; wire [2.5:0] w; endmodule
module m; wire [1'bx:0] w; endmodule
module m; int a[-1]; endmodule
module m; int a[0]; endmodule
module m; int a[1'bx]; endmodule
module m; int q[$:-1]; endmodule
module m; initial #(-1) ; endmodule
module m; initial wait; endmodule
module m; initial wait fork endmodule
module m; initial fork join_nosuch endmodule
module m; initial repeat endmodule
module m; initial for (int i = 0; i < 2) ; endmodule
module m; initial case (1) endcase endmodule
module m; initial case (1) default: ; default: ; endcase endmodule
module m; initial unique if (1) ; else nosuch; endmodule
module m; initial @(posedge 1.5) ; endmodule
module m; initial @nosuch ; endmodule
module m; initial @(*) ; always @(posedge) ; endmodule
interface i; endinterface module m; i u; endmodule
interface i; int x; modport p(input y); endinterface module m; i u(); endmodule
interface i; int x; modport p(input x); endinterface module s(i.q b); endmodule module m; i u(); s v(u); endmodule
interface i; int x; modport p(input x); endinterface module s(i.p b); initial b.x = 1; endmodule module m; i u(); s v(u); endmodule
interface i; endinterface module s(i b); endmodule module m; s v(); endmodule
interface i; endinterface module s(i b); endmodule module m; int x; s v(x); endmodule
interface i; endinterface interface j; endinterface module s(i b); endmodule module m; j u(); s v(u); endmodule
interface i; modport p(import f); endinterface module m; i u(); endmodule
interface i; int x; modport p(import x); endinterface module m; i u(); endmodule
class c; endclass module m; c o = new(5); endmodule
class c; function new(int x); endfunction endclass module m; c o = new; endmodule
class c; int x; int x; endclass module m; endmodule
class c; int x; endclass module m; c o; initial o.y = 5; endmodule
class c; local int x; endclass module m; c o = new; initial o.x = 5; endmodule
class c; protected int x; endclass module m; c o = new; initial o.x = 5; endmodule
class c; const int x = 1; endclass module m; c o = new; initial o.x = 5; endmodule
class c; function void f; endfunction endclass module m; c o; initial o.g(); endmodule
class c; function void f; endfunction endclass module m; c o; int x; initial x = o.f(); endmodule
class c extends nosuch; endclass module m; endmodule
class c extends c; endclass module m; endmodule
class a; endclass class c extends a; function new; this.x = 1; super.new(); endfunction endclass module m; endmodule
class c; function new; super.new(); endfunction endclass module m; endmodule
class a; function new(int x); endfunction endclass class c extends a; endclass module m; endmodule
class a; virtual function int f; endfunction endclass class c extends a; function void f; endfunction endclass module m; endmodule
class a; virtual function int f(int x); endfunction endclass class c extends a; function int f(string x); endfunction endclass module m; endmodule
class a; virtual function int f(int x); endfunction endclass class c extends a; function int f(int x, int y); endfunction endclass module m; endmodule
class a; pure virtual function int f; endclass module m; endmodule
virtual class a; pure function int f; endclass module m; endmodule
virtual class a; endclass module m; a o = new; endmodule
virtual class a; pure virtual function int f; endclass class c extends a; endclass module m; endmodule
class a; endclass class b; endclass module m; a x; b y; initial x = y; endmodule
class a; endclass module m; a x; initial x = 5; endmodule
class a; endclass module m; a x; initial $display(x + 1); endmodule
class a; extern function int f; endclass module m; endmodule
class a; endclass function int a::f; endfunction module m; endmodule
class a; extern function int f; endclass function void a::f; endfunction module m; endmodule
class a; static int x; function int f; return this.x; endfunction static function int g; return this.x; endfunction endclass module m; endmodule
class a; int x; static function int g; return x; endfunction endclass module m; endmodule
module m; initial $display(this); endmodule
module m; initial $display(super.x); endmodule
module m; initial $display(null + 1); endmodule
interface class c; endclass module m; endmodule
class c #(int p = 1); endclass module m; endmodule
class c; function int f; endfunction : g endclass module m; endmodule
class c; endclass : d module m; endmodule
class c; rand int x; constraint k {x > y;} endclass module m; endmodule
module m; clocking cb @(posedge nosuch); endclocking endmodule
module m; default clocking nosuch; endmodule
module m; initial ##1; endmodule
module m; assert property (@(posedge nosuch) 1); endmodule
module m; logic a; assert property (a); endmodule
module m; logic a; assert property (@(posedge a) nosuch); endmodule
module m; logic a; assert property (@(posedge a) a ##[2:1] a); endmodule
module m; logic a; assert property (@(posedge a) $past(a, 0)); endmodule
module m; logic a; assert property (@(posedge a) $rose()); endmodule
module m; logic a; property p; @(posedge a) a; endproperty assert property (p(1)); endmodule
module m; logic a; property p(x); @(posedge a) x; endproperty assert property (p); endmodule
module m; specify specparam p = nosuch; endspecify endmodule
module m(input a, output b); specify (a => c) = 1; endspecify endmodule
module m(input a, output b); specify (a => b) = (1, 2, 3, 4); endspecify endmodule
module m(input a, output b); specify (b => a) = 1; endspecify endmodule
module m(input a, output b); specify $setup(a, posedge b, -1); endspecify endmodule
module m(input a, output b); specify $setup(a, posedge b, 1, 5); endspecify endmodule
module m(input a, output b); wire n; specify $setup(a, posedge b, 1, n); endspecify endmodule
module m(input a, output b); specify $width(a, 1); endspecify endmodule
module m; bind nosuch m2 u(); endmodule
module m; bind m nosuch u(); endmodule
import nosuch::*; module m; endmodule
package p; int x; endpackage import p::y; module m; endmodule
package p; int x; endpackage package q; int x; endpackage module m; import p::*; import q::*; initial x = 1; endmodule
package p; module s; endmodule endpackage module m; endmodule
package p; endpackage : q module m; endmodule
import "DPI-C" function int f(nosuch x); module m; endmodule
import "DPI" function int f(int x); module m; endmodule
import "DPI-X" function int f(int x); module m; endmodule
export "DPI-C" function nosuch; module m; endmodule
timeunit 5ns; module m; endmodule
module m; timeunit 1ps; timeprecision 1ns; endmodule
module m; timeunit 3ns; endmodule
`timescale 1ps/1ns
`timescale 1/1ns
`timescale foo
`define
`define f(x
`define f(x) x
`undef
`include
`ifdef
`ifdef X
`else
`endif
`elsif X
`nosuch
`line
`default_nettype nosuch
`unconnected_drive foo
`begin_keywords "foo"
`end_keywords
`resetall foo
`celldefine foo
`pragma protect begin
module m; int x; initial x = $clog2(); endmodule
module m; real r; initial r = 1.0 << 1; endmodule
module m; real r; initial r += 1.5; endmodule
module m; real r; int i; initial i |= r; endmodule
module m; timeprecision 1ns; timeunit 1ps; endmodule
module m; timeprecision 1ns; timeunit 1us; endmodule
module m; timeprecision 1ns; endmodule
module m; timeunit 1ps / 1ns; endmodule
module m; logic [31:0] w[1 << 26]; endmodule
EOF

rm -rf r
mkdir r
n=100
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

n=100
while IFS= read -r line; do
  n=$((n + 1))
  printf '%s\n' "$line"
  msg=$(grep -m 1 -E '(error|fatal|warning): |Assert|\*\*\*' r/$n.sv.msg \
          | sed -e 's/^[^ ]*[.]sv:/:/')
  printf '%s: %s\n' "$(cat r/$n.sv.rc)" "$msg"
done < c.txt > out.txt

diff -u $TESTDIR/regress/gold/syntax6.txt out.txt
