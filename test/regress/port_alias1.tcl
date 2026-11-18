proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run 1 ns
expect {examine /a} 1
expect {examine /u/i} 1
expect {examine /u/o} 0
expect {examine /u/v} 1111
expect {examine /b} 0
puts PASSED
