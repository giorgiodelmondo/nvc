# Force with times: lists of values, repeat and cancel

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc expect_error {script expected} {
    if {![catch {uplevel 1 $script} msg]} {
        return -code error "$script did not fail"
    } elseif {![string match $expected $msg]} {
        return -code error "$script failed with '$msg' (expected '$expected')"
    }
}

# A force between two runs acts at the time the run reached, not at the
# time of the last event
run 12 ns
expect {set now} 10000000
force /clk '1'
expect {set now} 12000000
expect {examine /clk} {'1'}
run 3 ns
expect {examine /rises /last} {1 {12000000 FS}}
run 3 ns
force /clk '0'
expect {set now} 18000000
noforce /clk
run 2 ns
expect {examine /rises /falls} {1 1}
deposit /rst '1'
expect {set now} 20000000
run 5 ns
expect {examine /rst_at} {20000000 FS}

# Clock with a repeated list, times count from now (25 ns)
expect {force -json /clk '0' 0 '1' {5 ns} -repeat {10 ns}} \
    {{"v":1,"name":"/clk","width":1,"pending":[{"time":30000000,"value":"'1'"},{"time":35000000,"value":"'0'"}],"repeat":10000000}}
expect {examine /clk} {'0'}
run 4 ns
expect {examine /clk /rises} {'0' 1}
run 1 ns
expect {examine /clk /rises /last} {'1' 2 {30000000 FS}}
run 7 ns                                ;# Now 37 ns, between two edges
expect {examine /clk /rises /falls} {'0' 2 2}
run 100 ns
expect {examine /rises /falls /last} {12 12 {130000000 FS}}

# A breakpoint between two edges and at the time of an edge
breakpoint add 143 ns
breakpoint add 150 ns
expect {run -json 1 us} {{"v":1,"now":140000000,"delta":1,"status":"breakpoint","breakpoint":{"id":1,"time":143000000}}}
expect {run} {breakpoint 2 at 150000000 fs}
expect {examine /clk /rises /last} {'1' 14 {150000000 FS}}
expect {step -time; set now} 155000000

# Released in the middle of a period: nothing pending is left
run 2 ns
noforce /clk
expect_error {noforce /clk} {signal /clk is not forced}
expect {force -json} {{"v":1,"forces":[]}}
expect {run -json 100 ns} {{"v":1,"now":157000000,"delta":0,"status":"finished"}}
expect {examine /rises /falls} {14 14}

# List of a vector that is not repeated, now 257 ns
expect {force -json /vec X"1" {1 ns} "0110" 2500ps X"F" 1 us} \
    {{"v":1,"name":"/vec","width":4,"pending":[{"time":258000000,"value":"\"0001\""},{"time":259500000,"value":"\"0110\""},{"time":1257000000,"value":"\"1111\""}]}}
expect {examine /vec} {"0000"}
run 1 ns
expect {examine /vec /seen /vecs} {{"0001"} {"0001"} 1}
run 2 ns
expect {examine /vec /seen /vecs} {{"0110"} {"0110"} 2}
expect {force -json} {{"v":1,"forces":[{"name":"/vec","value":"\"0110\"","pending":[{"time":1257000000,"value":"\"1111\""}]}]}}
expect {run} {}
expect {set now} 1257000000
expect {examine /vec /vecs} {{"1111"} 3}
expect {force -json} {{"v":1,"forces":[{"name":"/vec","value":"\"1111\"","pending":[]}]}}

# Replaced by another force, the present value stays until its first time
force /vec "0011" 0 "1100" {10 ns} -repeat {20 ns}
run 11 ns
expect {examine /vec} {"1100"}
force /vec "1010" {5 ns}
run 4 ns
expect {examine /vec /vecs} {{"1100"} 5}
run 20 ns
expect {examine /vec /vecs} {{"1010"} 6}
force /vec "0101" -cancel {7 ns}
run 6 ns
expect {examine /vec} {"0101"}
run 1 ns
expect {examine /vec /seen /vecs} {{"0000"} {"0000"} 8}
expect_error {noforce /vec} {signal /vec is not forced}

# Cancelled between two edges, a plain force replaces a list
force /clk '1' 0 '0' {1 ns} -repeat {2 ns} -cancel {5500 ps}
run
expect {examine /clk /rises /falls} {'0' 17 17}
force -repeat {2 ns} -cancel {10 ns} /clk '1' 0 '0' {1 ns}
run 1 ns
force /clk '1'
expect {run -json 1 us} {{"v":1,"now":1305500000,"delta":3,"status":"finished"}}
expect {examine /clk /rises} {'1' 19}
noforce *

# Released before the first value
force /clk '1' {5 ns}
noforce /clk
run 10 ns
expect {examine /clk /rises} {'0' 19}
force /clk '1' {5 ns}
noforce *
run 10 ns
expect {examine /rises} 19

# Real values can be shown
force /r 2.5 0 -1e-3 {1 ns}
expect {examine /r} 2.5
expect {force -json} {{"v":1,"forces":[{"name":"/r","value":"2.5","pending":[{"time":2326500000,"value":"-0.001"}]}]}}
run 1 ns
expect {examine /r} -0.001
noforce /r
expect {examine /r} 0.5

# Restart applies the whole list again from time zero
force /clk '0' 0 '1' {5 ns} -repeat {10 ns}
force /vec "1111" {3 ns}
force /rst '1' 0 '0' {4 ns} -cancel {6 ns}
run 50 ns
expect {restart -json} {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":0,"forces":2}}
expect {force -json} {{"v":1,"forces":[{"name":"/clk","value":"'0'","pending":[{"time":5000000,"value":"'1'"},{"time":10000000,"value":"'0'"}],"repeat":10000000},{"name":"/vec","value":null,"pending":[{"time":3000000,"value":"\"1111\""}]}]}}
expect {examine /rises} 0
run 27 ns
expect {examine /rises /last /vec /vecs} {3 {25000000 FS} {"1111"} 1}
restart -noforce
run 100 ns
expect {examine /rises /clk /vecs} {0 '0' 0}

# Wrong arguments change nothing
expect_error {force /clk} {syntax error*}
expect_error {force /clk '0' 0 '1'} {value ''1'' has no time}
expect_error {force /clk '0' 0 '1' -repeat {10 ns}} {value ''1'' has no time}
expect_error {force /clk '0' 5} {time '5' has no unit}
expect_error {force /clk '0' 5 parsecs} {time '5' has no unit}
expect_error {force /clk '0' {5 parsecs}} {invalid time unit in '5 parsecs'}
expect_error {force /clk '0' ns} {invalid time 'ns'}
expect_error {force /clk '0' {-5 ns}} {invalid time '-5 ns'}
expect_error {force /clk '0' {0.5 fs}} {time '0.5 fs' is not a multiple of 1 fs}
expect_error {force /clk '0' {99999999999 ms}} {time '99999999999 ms' is too large}
expect_error {force /clk '0' {5 ns} '1' {5 ns}} {*ascending order}
expect_error {force /clk '0' 0 '1' {5 ns} -repeat {5 ns}} {the repeat time must be longer*}
expect_error {force /clk '0' -repeat 0} {the repeat time must be longer*}
expect_error {force /clk '0' {5 ns} -cancel {5 ns}} {the cancel time must be after*}
expect_error {force /clk '0' -cancel 0} {the cancel time must be after*}
expect_error {force /clk '0' -repeat} {syntax error*}
expect_error {force /clk '0' 0 '2' {5 ns}} {value ''2'' is not valid for type BIT}
expect_error {force /nothing '0' 0 '1' {5 ns}} {cannot find name '/nothing'}
expect {force -json} {{"v":1,"forces":[]}}
