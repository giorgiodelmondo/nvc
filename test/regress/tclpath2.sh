set -xe

cat >tclpath2.tcl <<'EOF'
proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        error "$script returned '$actual' (expected '$expected')"
    }
}

run 1 ps

set all [find objects -r /]
if {[llength $all] != [llength [lsort -unique $all]]} {
    error "paths are not unique: $all"
}

# Only names that would be the same in lower case keep their spelling
expect {lsort [find objects /]} \
    {/A /CLK /a /clk /initial#20#2/K /initial#20#2/k /only /q1 /q2 /x1 /x2}
expect {lsort [find regions /*/]} {/U/ /other/ /u/}
expect {lsort [find objects /u]} {/u/A /u/P /u/Q /u/a /u/clk /u/p /u/q}
expect {lsort [find objects /other]} \
    {/other/A /other/P /other/Q /other/a /other/clk /other/p /other/q}

# The same spelling comes first
expect {examine /a /A} {1 1}
expect {examine /CLK /clk} {0 7}
expect {examine /u/P /u/p /U/P /U/p} {1 2 1 2}
expect {examine /only /Only /ONLY /other/clk /Other/Clk /OTHER/CLK} \
    {1 1 1 0 0 0}
expect {examine /U/q /U/Q /u/Q /X2 /x2} {1111 1111 1111 1111 1111}
expect {dict get [describe /A] name} A
expect {dict get [describe -location /A] column} 14
expect {dict get [describe -location /a] column} 7

set hits {}
when {/A == 0} {lappend hits A}
when {/a == 0} {lappend hits a}
when {ONLY == 0} {lappend hits only}
force /A 0
force /U/clk 1
run 1 ps
expect {examine /a /A /u/q /u/Q /U/q /U/Q} {1 0 0000 1111 1111 0000}
expect {examine /u/clk /U/clk} {0 1}
expect {set hits} A
force /only 0
run 1 ps
expect {set hits} {A only}
expect {noforce /a} {error: signal /a is not forced}
exit
EOF

nvc -a $TESTDIR/regress/tclpath2.v -e tclpath2 \
    --do --format=live --wave=out.lvw tclpath2.tcl

# The scopes of the waveform have the same names
sed -n 's/^S [0-9]* //p' out.lvw | tr -d '\r' >scopes.txt
printf 'tclpath2\nu\nU\nother\n' | diff -u - scopes.txt
