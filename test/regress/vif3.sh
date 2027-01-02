set -xe

# The interface, the package with the classes and the design are analysed
# separately

cat >intf.sv <<'EOF'
interface bus_if #(parameter W = 8) (input logic clk); logic [W-1:0] d = 0; logic req = 0; logic [W-1:0] mem [4]; wire [W-1:0] inv = ~d; real r = 1.5; string s = "a";
 task automatic put(input logic [W-1:0] x); @(posedge clk); d <= x; req <= 1; @(posedge clk); req <= 0; endtask
 function automatic logic [W-1:0] peek(); return inv; endfunction
 logic [W-1:0] seen[$]; always @(posedge clk) if (req) seen.push_back(d);
endinterface
EOF

cat >pack.sv <<'EOF'
package vp;
 virtual bus_if#(16) gv;
 class base; virtual function void show(); endfunction endclass
 class drv extends base; virtual bus_if#(16) vif; int n; function new(virtual bus_if#(16) v); vif = v; endfunction
  task run(); repeat (3) begin n++; vif.put(16'h100 + n); end endtask endclass
 class mon; virtual bus_if#(16) vif; int k; task run(); forever begin @(posedge vif.clk iff vif.req); k += vif.d; end endtask endclass
endpackage
EOF

cat >top.sv <<'EOF'
module dut(bus_if b); logic [15:0] q; always_ff @(posedge b.clk) if (b.req) q <= b.d; endmodule
module top; import vp::*; logic clk = 0; always #5 clk = ~clk; bus_if #(16) b(clk); dut u(b); drv d; mon m;
 initial begin d = new(b); m = new; m.vif = b; gv = b; fork m.run(); join_none d.run(); #20;
  if (m.k !== 16'h306) $display("bad k %h", m.k); if (u.q !== 16'h103) $display("bad q %h", u.q);
  if (gv.peek() !== ~16'h103) $display("bad peek"); if (gv.seen.size() != 3) $display("bad seen %0d", gv.seen.size());
  force gv.d = 16'hbeef; #1 if (b.d !== 16'hbeef || gv.peek() !== 16'h4110) $display("bad force"); gv.d = 1; #1 if (b.d !== 16'hbeef) $display("bad force2"); release gv.d; gv.d = 2; #1 if (b.d !== 2) $display("bad release");
  gv.mem[2] = 7; gv.mem[1][3:0] = 5; if (b.mem[2] !== 7 || b.mem[1][3:0] !== 5) $display("bad mem"); gv.r = 2.5; gv.s = {gv.s, "b"}; if (b.r != 2.5 || b.s != "ab") $display("bad rs");
  $display("PASSED"); $finish; end endmodule
EOF

nvc -a intf.sv
nvc -a pack.sv
nvc -a top.sv
nvc -e top -r | tee out
grep PASSED out
! grep bad out

nvc -e --jit --no-save top -r --wave=top.fst --dump-arrays | tee out
grep PASSED out

# The initial value is assigned before the events are waited for, also
# when the design is loaded from the library
cat >event.sv <<'EOF'
interface evt; logic [7:0] data = 0; endinterface
module event1;
  evt a(); virtual evt v = a; int n;
  always @(v.data) n++;
  initial begin
    #1 a.data = 1;
    #1 if (n == 1) $display("PASSED");
  end
endmodule
EOF
nvc -a event.sv
nvc -e event1
nvc -r event1 | grep PASSED

# The position of the members is different
sed 's/logic req/logic other; logic req/' intf.sv >intf2.sv
nvc -a intf2.sv
! nvc -e top 2>err
cat err
grep "depends on WORK.BUS_IF" err

# A null virtual interface
cat >null.sv <<'EOF'
interface bus; logic [7:0] d = 0; function void f(); endfunction endinterface
module null1; virtual bus v;
initial begin
  v.d = 1;
end endmodule
module null2; virtual bus v; bus b();
initial begin
  v = b; v.f(); v = null; #1
  v.f();
end endmodule
module null3; virtual bus v;
initial begin
  @(v.d);
end endmodule
EOF
nvc -a null.sv

check_null () {
  ! nvc -e --jit --no-save $1 -r 2>err
  cat err
  grep -F "null.sv:$2" err
  grep -F "$3 cannot be used as the virtual interface is null" err
}

check_null null1 4 "'d'"
check_null null2 9 "'f'"
check_null null3 13 "'d'"
