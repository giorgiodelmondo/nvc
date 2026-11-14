# The live waveform stream is flushed when a process stops at a breakpoint

proc records {file} {
    set f [open $file r]
    set result {}
    foreach line [split [read $f] "\n"] {
        switch -glob -- $line {
            "#*" { lappend result [string range $line 1 end] }
            "[0-9]* L *" { lappend result [lindex $line 2] }
        }
    }
    close $f
    return $result
}

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

# Stops at 20 ns before the second assignment: the change at 10 ns and the
# time of the stop are in the stream, the value at 20 ns is not yet
set log {}
breakpoint add -command {
    lappend ::log $now [records livedbg1.lvw]
    run
} tcldbg3.vhd:16

run 30 ns

set c0 [string repeat 0 32]
set c1 [string repeat 0 31]1
set c2 [string repeat 0 30]10

expect {set log} [list 20000000 [list 0 $c0 10000000 $c1 20000000]]
expect {records livedbg1.lvw} \
    [list 0 $c0 10000000 $c1 20000000 $c2 30000000]
