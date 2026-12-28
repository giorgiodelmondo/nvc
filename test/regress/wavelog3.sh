set -xe

# The signals in an FST or VCD file are selected before the first run

cat >wavelog3.vhd <<'EOT'
entity wavelog3 is
end entity;

architecture test of wavelog3 is
    signal clk     : bit;
    signal x, y, z : integer := 0;
    signal none    : bit;
begin
    clk <= not clk after 5 ns;
    x <= x + 1 when clk'event and clk = '1';
    y <= x;
    z <= x + 1;
end architecture;
EOT
nvc -a wavelog3.vhd -e wavelog3

vars() {
   awk '$1 == "$var" { printf "%s ", $5 }' $1
}

cat >log1.tcl <<'EOT'
if {[log -status] ne "all"} { error "status" }
if {[log /x /none] != 2} { error "count" }
if {[log] ne "/x /none" || [log -status] ne "some"} { error "names [log]" }
log /y
nolog /none
run 12 ns
if {[log /x] != 1 || [nolog /z] != 1} { error "no change" }
foreach cmd {{log /z} {nolog /x} {log -r /*}} {
    if {![catch $cmd msg] || ![string match "*after the first run" $msg]} {
        error "no error for $cmd"
    }
}
run 10 ns
EOT
nvc --do --format=vcd --wave=log1.vcd wavelog3 log1.tcl
[ "$(vars log1.vcd)" = "x y " ]
grep '^#5000000' log1.vcd
grep '^#15000000' log1.vcd

# The selection can change before the first run after a restart
cat >log2.tcl <<'EOT'
nolog /x /none
run 12 ns
restart
if {[log] ne "/clk /y /z"} { error "names [log]" }
log /none
nolog /clk
run 7 ns
EOT
nvc --do --format=vcd --wave=log2.vcd wavelog3 log2.tcl
[ "$(vars log2.vcd)" = "y z none " ]
! grep '^#1' log2.vcd

# Restart without a run
cat >log3.tcl <<'EOT'
log /z
restart
EOT
nvc --do --format=vcd --wave=log3.vcd wavelog3 log3.tcl
[ "$(vars log3.vcd)" = "z " ]

cat >log4.tcl <<'EOT'
if {[log -status] ne "none"} { error "status" }
run 12 ns
EOT
nvc --do --format=vcd --wave=log4.vcd --log=none wavelog3 log4.tcl
[ "$(vars log4.vcd)" = "" ]
grep 'enddefinitions' log4.vcd

echo "run 12 ns" >log5.tcl
nvc --do --format=vcd --wave=log5.vcd wavelog3 log5.tcl
[ "$(vars log5.vcd)" = "clk x y z none " ]

echo "log /x; run 12 ns" >log6.tcl
nvc --do --wave=log6.fst wavelog3 log6.tcl
[ -s log6.fst ]
