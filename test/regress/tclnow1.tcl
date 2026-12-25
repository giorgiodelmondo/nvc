# Changes made between two runs happen at the time the first one ended,
# also when there were no events at that time

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run 12 ns
expect {set now} 10000000
force /clk '1'
expect {set now} 12000000
run 1 ns
expect {examine /count /clk_at} {1 {12000000 FS}}

deposit /d '1'
expect {set now} 13000000
run 2 ns
expect {examine /d_at} {13000000 FS}

force /forced '1'
run 3 ns
expect {examine /d_at} {15000000 FS}
noforce /forced
expect {examine /forced} {'0'}
run 5 ns
expect {examine /d_at} {18000000 FS}

# Runs still end where they ended before
force /clk '0'
expect {set now} 23000000
run 10 ns
force /clk '1'
run
expect {examine /count /clk_at} {2 {33000000 FS}}
