proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

# Nothing happens between 40 ns and 150 ns
expect {run -json 100 ns} {{"v":1,"now":40000000,"delta":1,"status":"paused"}}
expect {examine /x} '1'

# The next run starts at 100 ns where the previous one stopped, not at
# the time of the last event, and so reaches the event at 150 ns
expect {run -json 100 ns} {{"v":1,"now":150000000,"delta":1,"status":"finished"}}
expect {examine /x} '0'
