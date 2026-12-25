# Force with times: Verilog variables and nets

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run 2 ns
force /clk 0 0 1 {5 ns} -repeat {10 ns}
run 13 ns                               ;# To 15 ns, edges at 7 and 12
expect {expr 0b[examine /rises]} 1
expect {expr 0b[examine /falls]} 1
expect {examine /q} 0101

# Nets, whole and through a port
set changes [examine /changes]
force /w 0000 0 1xz1 {4 ns}
expect {examine /w} 0000
run 5 ns                                ;# To 20 ns, edge at 17 ns
expect {examine /w /q} {1xz1 0000}
expect {expr 0b[examine /changes] - 0b$changes} 2
expect {examine /v} 0101
run 10 ns
expect {examine /q} 1xz1
noforce /w                              ;# Driven value again
expect {examine /w} 0101
force /net 0
run 20 ns
expect {examine /q} 1xz1
noforce /net
run 10 ns
expect {examine /q} 0101

# A variable keeps the forced value until it is next assigned
force /v 8'h0A
noforce /v
run 1 ns
expect {examine /v /w} {1010 1010}
force /v 0011 -cancel {2 ns}
run 3 ns
expect {examine /v /w} {0011 0011}

force /r 2.25
expect {examine /r} 2.25
expect {force -json /r 1 0 3.5 {1 ns}} {{"v":1,"name":"/r","width":1,"pending":[{"time":65000000,"value":"3.5"}]}}
run 1 ns
expect {examine /r} 3.5
noforce /r

# The design waits for the forced clock only: runs until $finish
expect {run -json} {{"v":1,"now":397000000,"delta":0,"status":"paused"}}
expect {expr 0b[examine /rises]} 40
puts PASSED
