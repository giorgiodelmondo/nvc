set -xe

cat >wavelog2.sv <<'EOT'
`timescale 1ns/1ns
module sub (input clk, input [7:0] i);
   reg [7:0] q = 0;
   always @(posedge clk) q <= i;
endmodule

module wavelog2;
   typedef struct { logic [3:0] x; int y; } st_t;
   reg clk = 0;
   reg [7:0] a = 0;
   wire [7:0] w = a + 1;
   st_t s;
   sub u (clk, w);
   always #5 clk = ~clk;
   always @(posedge clk) begin
      a = a + 1;
      a = a + 16;
      s.x = a;
      s.y = a;
   end
endmodule
EOT

nvc --std=2008 -a wavelog2.sv -e wavelog2

# Commands given in the middle of a time step
cat >step.tcl <<'EOT'
proc hit {} {
    global n
    switch [incr n] {
        1 { log /a }
        2 { log /s/x; nolog /a }
        3 { nolog /s; log /a; nolog /a; log /a }
        4 { nolog /a; log /s.x; nolog /s }
    }
}
set n 0
breakpoint add -command { hit; run } wavelog2.sv:17
run 38 ns
if {$n != 4 || [log -status] ne "none"} { error "wrong status" }

# The value is deposited at the start of the next cycle
breakpoint delete all
log /w
deposit /a 8'h30
nolog /w
if {[log] ne ""} { error "w is logged" }
run 2 ns

when {/u/q == 8'h42} { log /u/q; nolog /clk }
log /clk
run 25 ns

# Stop in the middle of a time step, then restart
log /a
breakpoint add -command { nolog /a; restart } wavelog2.sv:17
run 10 ns
if {[log] ne "/u/q"} { error "logged [log]" }
breakpoint delete all
run 7 ns
EOT
nvc --std=2008 --do --format=live --wave=step.lvw --log=none wavelog2 step.tcl
sed -n '/^E/,$p' step.lvw >actual.txt
diff -u $TESTDIR/regress/gold/wavelog2.lvw actual.txt

# Everything is recorded by default
cat >all.tcl <<'EOT'
if {[log -status] ne "all" || [log -r /*] != [llength [log]]} {
    error "not all signals"
}
run 20 ns
nolog /u/q
EOT
nvc --std=2008 --do --format=live --wave=all.lvw wavelog2 all.tcl
nvc --std=2008 --do --format=live --wave=all2.lvw --log=all wavelog2 all.tcl
cmp all.lvw all2.lvw
[ $(grep -c '^W' all.lvw) = 1 ]

# All signals are defined but there are no values
nvc --std=2008 -r --format=live --wave=none.lvw --log=none --stop-time=20ns \
    wavelog2
grep '^V' all.lvw >expect.txt
grep '^V' none.lvw >actual.txt
diff -u expect.txt actual.txt
sed -n '/^E/,$p' none.lvw >actual.txt
cat >expect.txt <<EOT
E
W 1 7 0
#20000000
EOT
diff -u expect.txt actual.txt
