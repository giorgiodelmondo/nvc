# Source line breakpoints are checked against the design

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc expect_error {script expected} {
    if {![catch {uplevel 1 $script} msg]} {
        return -code error "$script did not fail"
    } elseif {$msg ne $expected} {
        return -code error "$script failed with '$msg' (expected '$expected')"
    }
}

expect_error {breakpoint add nothing.vhd:5} \
    {no source file of the design matches 'nothing.vhd'}
expect_error {breakpoint add tcldbg3.vhd:500} \
    {no statement at or after line 500 of tcldbg3.vhd}
expect {breakpoint list} {}

# Lines without a statement move to the next statement
expect {breakpoint add -json tcldbg3.vhd:14} \
    {{"v":1,"id":1,"file":"tcldbg3.vhd","line":14}}
expect {breakpoint add -json tcldbg3.vhd:12} \
    {{"v":1,"id":2,"file":"tcldbg3.vhd","line":14,"requested":12}}
expect {breakpoint add tcldbg3.vhd:2} 3
expect {breakpoint list} [list \
    {id 1 file tcldbg3.vhd line 14 hits 0} \
    {id 2 file tcldbg3.vhd line 14 hits 0} \
    {id 3 file tcldbg3.vhd line 9 hits 0}]
breakpoint delete all

set log {}
breakpoint add -command {lappend ::log $now; run} tcldbg3.vhd:13
run
expect {set log} {10000000}
