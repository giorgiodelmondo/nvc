# SIGINT ends the run of a script before the next time step, and the
# simulation can go on from there

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

exec sh -c "sleep 2; kill -INT [pid]" &
set result [run]
if {![regexp {^interrupted at ([0-9]+) fs$} $result -> t] || $t < 1000000000} {
    error "run returned '$result'"
}
expect {set now} $t

# A run with a time starts at the time of the interrupt
expect {run 100 ns} {}
expect {set now} [expr {$t + 100000000}]
expect {examine /count} [expr {($now / 1000000 + 5) / 10}]

# Time breakpoints still apply
breakpoint add [expr {$now / 1000000 + 52}] ns
expect {run 1 us} "breakpoint 1 at [expr {$t + 152000000}] fs"
