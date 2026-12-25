# Conditions and hit counts of source line breakpoints

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc note {args} {
    global log now
    lappend log "[expr {$now / 1000000}] $args"
    run
}

set src tclcond1.vhd
set log {}

# Variables of the process and parameters of the loops around the line
expect {breakpoint add -json -condition {v.a = 2 and i = 3 and j = 1} \
            -command {note [examine /u1/p1/v]} $src:31} \
    {{"v":1,"id":1,"file":"tclcond1.vhd","line":31,"condition":"v.a = 2 and i = 3 and j = 1"}}
expect {run 20 ns} {}
expect {set log} {{15 {(a => 2, b => 10)}} {15 {(a => 2, b => 12)}}}
expect {breakpoint list} \
    {{id 1 file tclcond1.vhd line 31 hits 2 condition {v.a = 2 and i = 3 and j = 1}}}
breakpoint delete 1

# Generics, signals of the region and those around it
set log {}
breakpoint add -condition {step = 2 and acc >= 12 and q1 = 12 and /clk} \
    -command {note acc [examine /u2/acc]} $src:34
expect {run 20 ns} {}
expect {set log} {{25 acc 12}}
breakpoint delete all

# Hits only count when the condition is true
restart
set log {}
expect {breakpoint add -json -hits 2 -command {note plain} $src:27} \
    {{"v":1,"id":3,"file":"tclcond1.vhd","line":27,"stop_hits":2}}
expect {breakpoint add -hits 3 -condition {STEP = 1} -command {note third} \
            $src:27} 4
expect {run 40 ns} {}
expect {set log} \
    {{5 plain} {15 plain} {15 plain} {25 plain} {25 plain} {35 plain}\
         {35 plain}}
expect {breakpoint list -json} \
    {{"v":1,"breakpoints":[{"id":3,"file":"tclcond1.vhd","line":27,"hits":8,"stop_hits":2},{"id":4,"file":"tclcond1.vhd","line":27,"hits":4,"condition":"STEP = 1","stop_hits":3}]}}
breakpoint delete 3
expect {run 20 ns} {}
expect {lrange $log 7 end} {{45 third} {55 third}}

# The condition is kept by restart and the hits start again from zero
restart
expect {breakpoint list} \
    {{id 4 file tclcond1.vhd line 27 hits 0 condition {STEP = 1} stop_hits 3}}
set log {}
expect {run 30 ns} {}
expect {set log} {{25 third}}
breakpoint delete all

# Inside a subprogram
restart
set log {}
breakpoint add -condition {total = 3} -command {note [examine /u1/p1/total]} \
    $src:23
expect {run 10 ns} {}
expect {set log} {{5 3} {5 6}}
breakpoint delete all

# Stepping is not changed by a condition that is false
breakpoint add -condition {false_name = 1} $src:23
breakpoint add -condition {i = 4} $src:29
breakpoint delete 6
breakpoint add -condition {v.a = 1 and step = 1} -command {
    step -over -command {
        note line [dict get [lindex [stack] 0] line]
    }
} $src:27
set log {}
expect {run 10 ns} {}
expect {set log} {{15 line 28}}
breakpoint delete all

# Errors
expect {breakpoint add -condition {i = 1} $src:27} \
    {error: cannot find name 'i'}
expect {breakpoint add -condition {nope = 1} $src:27} \
    {error: cannot find name 'nope'}
expect {breakpoint add -condition {v = 1} $src:27} \
    {error: cannot use 'v' of type T_PAIR in a condition}
expect {breakpoint add -condition {v.a =} $src:27} \
    {error: unexpected end of condition 'v.a ='}
expect {breakpoint add -condition {total'event} $src:27} \
    {error: 'total' is not a signal}
expect {breakpoint add -hits 0 $src:27} {error: invalid number of hits '0'}
expect {breakpoint add -condition {clk} 200 ns} \
    {error: the -condition option needs a source line breakpoint}
expect {breakpoint add -hits 2 200 ns} \
    {error: the -hits option needs a source line breakpoint}
expect {breakpoint list -hits 2} \
    {error: syntax error, enter help breakpoint for usage}
expect {breakpoint list} {}
