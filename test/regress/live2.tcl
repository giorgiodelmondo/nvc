# The live waveform stream records the time each run reached

proc times {file} {
    set f [open $file r]
    set result {}
    foreach line [split [read $f] "\n"] {
        if {[string index $line 0] eq "#"} {
            lappend result [string range $line 1 end]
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

# The last event is at 40 ns but the run reached 100 ns
run 100 ns
expect {times live2.lvw} {0 40000000 100000000}

run 100 ns
expect {times live2.lvw} {0 40000000 100000000 150000000 200000000}

# No events are left but time still advances
run 10 ns
expect {times live2.lvw} \
    {0 40000000 100000000 150000000 200000000 210000000}

# A run without a time limit stops at the last event
run
expect {times live2.lvw} \
    {0 40000000 100000000 150000000 200000000 210000000}
