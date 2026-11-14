proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

# File names in the replies do not depend on the test directory
proc strip {json} {
    regsub -all {"file":"[^"]*tcldbg1.vhd"} $json {"file":"tcldbg1.vhd"} json
    return $json
}

set log {}

# Nothing is stopped yet
expect {catch {stack}} 1
expect {catch {locals}} 1
expect {catch {step -over}} 1
expect {catch {step -out}} 1
expect {catch {step -into -delta}} 1
expect {catch {step -command {}}} 1
expect {catch {breakpoint add tcldbg1.vhd}} 1
expect {catch {breakpoint add tcldbg1.vhd:0}} 1
expect {catch {breakpoint add tcldbg1.vhd:x}} 1
expect {catch {breakpoint add -command {} 10 ns}} 1

# Stop in the first process, then step into the function it calls, out of
# it, and over the procedure call
expect {breakpoint add -command {
    lappend ::log [strip [stack -json]] [locals -json] [locals]
    lappend ::log [catch {run 5 ns}] [catch {force /pulse 1}] \
        [catch {step -delta}] [catch {locals -frame 1}]
    step -command {
        lappend ::log [strip [stack -json]] [locals -json] \
            [locals -frame 1 -json]
        step -out -command {
            lappend ::log [strip [stack -json]]
            step -over -command {
                lappend ::log [strip [stack -json]]
                breakpoint delete 1
                run
            }
        }
    }
} tcldbg1.vhd:50} 1

# Variables and parameters of a procedure that waits
expect {breakpoint add -json -command {
    lappend ::log [locals -json] [locals -frame 1 -json]
    run
} tcldbg1.vhd:30} {{"v":1,"id":2,"file":"tcldbg1.vhd","line":30}}

expect {breakpoint list -json} \
    {{"v":1,"breakpoints":[{"id":1,"file":"tcldbg1.vhd","line":50,"hits":0},{"id":2,"file":"tcldbg1.vhd","line":30,"hits":0}]}}
expect {breakpoint list} \
    {{id 1 file tcldbg1.vhd line 50 hits 0} {id 2 file tcldbg1.vhd line 30 hits 0}}

expect {run -json 15 ns} {{"v":1,"now":10000000,"delta":1,"status":"paused"}}
expect {breakpoint list} {{id 2 file tcldbg1.vhd line 30 hits 2}}

expect {lindex $log 0} \
    {{"v":1,"frames":[{"level":0,"kind":"process","name":"/counter","symbol":"WORK.TCLDBG1.COUNTER","file":"tcldbg1.vhd","line":50}]}}
expect {lindex $log 1} \
    {{"v":1,"frame":0,"variables":[{"name":"total","kind":"variable","type":"INTEGER","value":"0"},{"name":"name","kind":"variable","type":"STRING","value":"\"abc\""},{"name":"flags","kind":"variable","type":"BIT_VECTOR","value":"\"0101\""},{"name":"ratio","kind":"variable","type":"REAL","value":"1.5"},{"name":"both","kind":"variable","type":"PAIR","value":"(a => 7, b => '1')"}]}}
expect {dict get [lindex [lindex $log 2] 0] value} 0
expect {dict get [lindex [lindex $log 2] 4] value} {(a => 7, b => '1')}
expect {lrange $log 3 6} {1 1 1 1}
expect {lindex $log 7} \
    {{"v":1,"frames":[{"level":0,"kind":"function","name":"double","symbol":"WORK.TCLDBG1.DOUBLE(I)I","file":"tcldbg1.vhd","line":11},{"level":1,"kind":"process","name":"/counter","symbol":"WORK.TCLDBG1.COUNTER","file":"tcldbg1.vhd","line":50}]}}
expect {lindex $log 8} {{"v":1,"frame":0,"variables":[]}}
expect {string match {*"name":"total"*"value":"0"*} [lindex $log 9]} 1
expect {lindex $log 10} \
    {{"v":1,"frames":[{"level":0,"kind":"process","name":"/counter","symbol":"WORK.TCLDBG1.COUNTER","file":"tcldbg1.vhd","line":51}]}}
expect {lindex $log 11} \
    {{"v":1,"frames":[{"level":0,"kind":"process","name":"/counter","symbol":"WORK.TCLDBG1.COUNTER","file":"tcldbg1.vhd","line":52}]}}

# The procedure stopped twice, at 6 ns and 7 ns
expect {lindex $log 12} \
    {{"v":1,"frame":0,"variables":[{"name":"s","kind":"parameter","type":"BIT","value":null},{"name":"n","kind":"parameter","type":"INTEGER","value":"2"},{"name":"acc","kind":"parameter","type":"INTEGER","value":"100"},{"name":"bits","kind":"parameter","type":"BIT_VECTOR","value":"\"0000\""},{"name":"tag","kind":"parameter","type":"STRING","value":"\"hello\""},{"name":"k","kind":"variable","type":"INTEGER","value":"1"}]}}
expect {lindex $log 13} \
    {{"v":1,"frame":1,"variables":[{"name":"sum","kind":"variable","type":"INTEGER","value":"100"},{"name":"mask","kind":"variable","type":"BIT_VECTOR","value":"\"0000\""},{"name":"ptr","kind":"variable","type":"INT_PTR","value":null},{"name":"ints","kind":"variable","type":"INT_ARRAY","value":"(1, 2)"}]}}
expect {lindex $log 14} \
    {{"v":1,"frame":0,"variables":[{"name":"s","kind":"parameter","type":"BIT","value":null},{"name":"n","kind":"parameter","type":"INTEGER","value":"2"},{"name":"acc","kind":"parameter","type":"INTEGER","value":"101"},{"name":"bits","kind":"parameter","type":"BIT_VECTOR","value":"\"0100\""},{"name":"tag","kind":"parameter","type":"STRING","value":"\"hello\""},{"name":"k","kind":"variable","type":"INTEGER","value":"2"}]}}
expect {llength $log} 16

# A stop without a command reads commands from standard input, which is
# empty here: the shell finishes the current cycle and quits
expect {breakpoint delete -json all} {{"v":1,"deleted":1}}
expect {breakpoint add tcldbg1.vhd:52} 3
expect {run -json} {{"v":1,"now":20000000,"delta":0,"status":"paused"}}
expect {breakpoint list} {{id 3 file tcldbg1.vhd line 52 hits 1}}
expect {examine /count} 8
