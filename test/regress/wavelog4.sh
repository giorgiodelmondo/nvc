set -xe

# Record variables of Verilog packages and of other top-level units

cat >wavelog4.sv <<'EOT'
package p;
  int cnt = 1;
  int other = 5;
endpackage
module top1;
  int a = 0;
  initial repeat (4) begin
    #1 a++;
    p::cnt += 2;
    p::other++;
  end
endmodule
module top2;
  int b = 10;
  initial repeat (4) #1 b++;
endmodule
EOT
nvc -a wavelog4.sv -e top1 top2

cat >run.tcl <<'EOT'
proc check {cmd expect} {
    set got [uplevel #0 $cmd]
    if {$got ne $expect} { error "$cmd: '$got' instead of '$expect'" }
}
check {log -status} none
check {log /p/cnt} 1
check {log} /p/cnt
run 2
check {log /top2/*} 1
check {nolog /p/*} 2
check {lsort [log]} /top2/b
check {log /*} 1
check {lsort [log]} {/a /top2/b}
run 1
check {log -r /*} 4
check {log -status} all
check {lsort [log]} {/a /p/cnt /p/other /top2/b}
restart
check {log -status} all
check {nolog -r /*} 4
check {log -r /p} 2
check {lsort [log]} {/p/cnt /p/other}
run
EOT
nvc --do --format=live --wave=w.lvw --log=none top1 run.tcl

[ "$(grep -c '^V' w.lvw)" = 4 ]
grep '^W' w.lvw

# A clocked process that reads a variable of a package runs when only this
# has changed
cat >idle.sv <<'EOT'
package q;
  int v = 0;
endpackage
module idle;
  logic clk = 0;
  int   r = 0;
  always #1 clk = ~clk;
  always @(posedge clk) r <= q::v;
  initial begin
    #20 q::v = 3;
    #2 if (r !== 3) $fatal(1, "r=%0d", r);
    #20 q::v = 4;
    #2 if (r !== 4) $fatal(1, "r=%0d", r);
    $display("PASSED");
    $finish;
  end
endmodule
EOT
nvc -a idle.sv -e idle -r | tee out
grep PASSED out
