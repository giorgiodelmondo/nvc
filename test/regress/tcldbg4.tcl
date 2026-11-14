# Time breakpoints added or deleted while a process is stopped apply to
# the run that was suspended

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

# Added while stopped: the resumed run ends there
breakpoint add -command {
    breakpoint delete all
    breakpoint add 52 ns
    run
} tcldbg4.vhd:14
expect {run} {breakpoint 2 at 52000000 fs}
expect {set now} 50000000
expect {breakpoint list} {}

# Deleted while stopped: the resumed run goes on to its own end
breakpoint add 120 ns
breakpoint add -command {breakpoint delete all; run} tcldbg4.vhd:14
expect {run 100 ns} {}
expect {set now} 150000000
expect {examine /count} 15
