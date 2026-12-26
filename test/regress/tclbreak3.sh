set -xe

cat >tclbreak3.tcl <<'EOF'
proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        error "$script returned '$actual' (expected '$expected')"
    }
}
proc hits {line} {
    set id [breakpoint add -command {lappend ::log $::now; run} \
                tclbreak3.v:$line]
    set ::log {}
    restart
    run
    breakpoint delete $id
    return $::log
}

# The kernel tests the event control but not the statement after it
expect {hits 17} {8 18 28 38}
expect {hits 18} {18 38}
expect {hits 21} {2 8 18 28 38}
expect {hits 31} {8 13 18 23 28 33 38 43}
exit
EOF

nvc -a $TESTDIR/regress/tclbreak3.v -e tclbreak3 --do tclbreak3.tcl
