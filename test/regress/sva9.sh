set -xe

# Concurrent assertions in the Tcl shell

cat >sva9.sv <<'EOT'
`timescale 1ns/1ns
module sva9_sub(input logic clk, a);
  logic [7:0] n = 0, last;
  always @(posedge clk) begin
    n <= n + 1;
    last <= $past(n);
  end
  s1: assert property (@(posedge clk) $rose(a) |-> ##1 !a) else
      $display("s1 %0t", $time);
endmodule

module sva9;
  logic clk = 0, a = 0;
  int fails = 0;
  sva9_sub u(clk, a);
  always #5 clk = ~clk;
  always @(negedge clk) a <= u.n[1];
  f1: assert property (@(posedge clk) disable iff (u.n < 2) a |-> u.n[1])
      else fails++;
  c1: cover property (@(posedge clk) a ##1 a);
endmodule
EOT

cat >sva9.tcl <<'EOT'
proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc check {} {
    run 42 ns
    expect {examine /u/last} 00000010
    expect {examine /u/n} 00000100
    expect {examine -all -json /} \
        [string map [list @ [string repeat 0 32]] \
             {{"v":1,"now":40000000,"delta":1,"values":["0","0","@"]}}]
    run 40 ns
    expect {examine /u/last} 00000110
}

# The variables for the sampled values are not visible
expect {regexp past [find objects -json -value /]} 0
expect {regexp past [find objects -json -value -r *]} 0
expect {regexp -all {"name":} [find objects -json -value -r *]} 7
expect {regexp -all {"name":"(s1|f1|f1#disable|c1)"} [processes -json]} 4
expect {regexp {"name":"a"} [describe -json /u/a]} 1
check
restart
check
force /a 1
run 20 ns
noforce /a
run 20 ns
EOT

nvc -a sva9.sv -e sva9
nvc --do sva9 sva9.tcl >out 2>&1
cat out
test $(grep -c "s1 35" out) -eq 2
grep "1 of 1 cover properties matched" out

# Also with a small heap and with the values of all signals in the wave dump
nvc -H 1m -r sva9 --stop-time=100ns --wave=sva9.vcd --format=vcd >out 2>&1
grep "s1 35" out
test $(grep -c past sva9.vcd) -eq 0
