# Source line breakpoints at statements that the kernel executes itself
# before it starts the process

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

proc where {} {
    set frame [lindex [stack] 0]
    return "[dict get $frame name]:[dict get $frame line]"
}

set src tclbreak2.vhd
set log {}

# The process starts for every event of the clock, not only the edges for
# which the condition is true
breakpoint add -command {note [where]} $src:14
expect {run 11 ns} {}
expect {lsort -unique $log} \
    {{0 /u1/p1:14} {0 /u2/p1:14} {10 /u1/p1:14} {10 /u2/p1:14}\
         {5 /u1/p1:14} {5 /u2/p1:14}}
expect {llength $log} 6
expect {breakpoint list} {{id 1 file tclbreak2.vhd line 14 hits 6}}

# Kept by restart
restart
set log {}
expect {run 6 ns} {}
expect {llength $log} 4
breakpoint delete all

# One added while the simulation is stopped in another process, which is
# then the only one
set log {}
breakpoint add -command {
    breakpoint delete 2
    breakpoint add -command {note [where]} $src:27
    run
} $src:53
expect {run 10 ns} {}
expect {lsort $log} \
    {{12 /u1/p3:27} {12 /u2/p3:27} {15 /u1/p3:27} {15 /u2/p3:27}}
breakpoint delete all
expect {examine /edges} 2

# Nothing stops when the breakpoint was deleted
set log {}
expect {run 100 ns} {}
expect {set log} {}
expect {examine /edges} 12

# Conditions and hit counts, on a line that also contains the statement
# inside the if
restart
breakpoint add -condition {count >= 2 and clk = '1'} -hits 3 \
    -command {note [where] [examine /u1/p2/count]} $src:22
expect {run 50 ns} {}
expect {set log} \
    {{35 /u1/p2:22 3} {35 /u2/p2:22 4} {45 /u1/p2:22 4} {45 /u2/p2:22 5}}
expect {breakpoint list} \
    {{id 4 file tclbreak2.vhd line 22 hits 6 condition {count >= 2 and clk = '1'} stop_hits 3}}
breakpoint delete all

# A simple assignment of a signal to another
restart
set log {}
breakpoint add -condition {init = '1'} -command {note [where] [examine /u2/r]} \
    $src:10
expect {run 20 ns} {}
expect {set log} {{0 /u2/_p0:10 '1'} {5 /u2/_p0:10 '0'} {15 /u2/_p0:10 '1'}}
breakpoint delete all

# An if or case statement stops once each time it is executed
restart
set log {}
breakpoint add -command {note if} $src:53
breakpoint add -command {note case} $src:60
expect {run 11 ns} {}
expect {set log} {{0 if} {0 case} {5 if} {5 case} {10 if} {10 case}}
breakpoint delete all

# Step into the process and over the condition
restart
set log {}
breakpoint add -condition {init = '1' and clk = '1'} -command {
    lappend log [where]
    step -over -command {
        lappend log [where]
        run
    }
} $src:14
expect {run 6 ns} {}
expect {set log} {/u2/p1:14 /u2/p1:15}
breakpoint delete all

set log {}
proc into {} {
    global log
    lappend log [where]
    if {[llength $log] < 40} {
        step -into -command into
    } else {
        run
    }
}
step -into -command into
foreach line {/u1/p1:14 /u2/p1:14 /u1/p2:22 /u1/p3:27} {
    if {$line ni $log} {
        error "step did not stop at $line: $log"
    }
}
