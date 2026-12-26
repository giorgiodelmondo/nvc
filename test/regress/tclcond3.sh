set -xe

cat >tclcond3.tcl <<'EOF'
# Escaped identifiers end at a space, which is not part of the name
proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        error "$script returned '$actual' (expected '$expected')"
    }
}

set log {}
when {\a+b == 1} {lappend log a}
when {(/\a+b == 1 && \x[1] [1] == 1)} {lappend log b}
when {\x[1] == 6 and not \odd( } {lappend log c}
when {\odd( && \a+b } {lappend log d}
when "\\both\\ == 1" {lappend log e}
when {/\u.1 /\z! /= 0} {lappend log f}
when {\u.1 /\z! 'event} {lappend log g}

run 3500 ps
expect {set log} {a b c d}
run
expect {lsort $log} {a b c d e f g}

expect {examine {/\a+b } {/\x[1] [2]} {/\u.1 /\z! } /u.1/z!} {1 1 1 1}
expect {when {\nope+ == 1} {}} {error: cannot find name '\nope+'}
exit
EOF

nvc -a $TESTDIR/regress/tclcond3.v -e tclcond3 --do tclcond3.tcl
