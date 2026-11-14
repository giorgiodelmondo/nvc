# The restart command initialises the design again and keeps the shell state

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc expect_error {script expected} {
    if {![catch {uplevel 1 $script} msg]} {
        return -code error "$script did not fail"
    } elseif {$msg ne $expected} {
        return -code error "$script failed with '$msg' (expected '$expected')"
    }
}

set kept "a variable"
proc twice {x} { expr {2 * $x} }

run 100 ns
expect {exa /n} 10
expect {exa /m} 10
expect {exa /p} 20
expect {exa /v} {"11111100"}

# Signals, process variables and package signals start again
expect {restart -json} \
    {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":0,"forces":0}}
expect {set now} 0
expect {exa /n} 0
expect {exa /m} 0
expect {exa /p} 0
expect {exa /v} {"00000000"}
expect {set kept} "a variable"
expect {twice 21} 42

run 50 ns
expect {exa /n} 5
expect {exa /m} 5
expect {exa /p} 10

expect_error {restart -foo} {syntax error, enter help restart for usage}
expect_error {restart now} {syntax error, enter help restart for usage}

# A restart without a run before it
expect {restart} {}
expect {restart} {}
expect {set now} 0

# Forces entered in the shell are applied again, deposits are not
force /v X"A5"
deposit /n 77
run 20 ns
expect {exa /v} {"10100101"}
expect {exa /n} 79
expect {restart -json} \
    {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":0,"forces":1}}
expect {exa /v} {"10100101"}
expect {exa /n} 0
run 30 ns
expect {exa /v} {"10100101"}
expect {exa /n} 3

# Only the parts still forced are kept, later forces win
force /n 5
noforce /n
force /v(7) '0'
force /v(3) '1'
noforce /v(0)
expect {restart -json} \
    {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":0,"forces":3}}
expect {exa /n} 0
expect {exa /v} {"00101100"}
run 10 ns
expect {exa /n} 1
expect {exa /v} {"00101101"}

expect {restart -noforce -json} \
    {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":0,"forces":0}}
expect {exa /v} {"00000000"}
run 10 ns
expect {exa /v} {"00000001"}
restart

# Time breakpoints that were not reached are kept
expect {breakpoint add 70 ns} 1
expect {breakpoint add 20 ns} 2
expect {run} {breakpoint 2 at 20000000 fs}
restart
expect {breakpoint list} {{id 1 time 70000000}}
expect {run} {breakpoint 1 at 70000000 fs}
expect {set now} 70000000
expect {exa /n} 7
restart

# A restart entered while a process is stopped at a source line is done
# when the interrupted run returns
set hits 0
breakpoint add -command {
    incr ::hits
    if {$::hits == 3} { restart -json } else { run }
} restart1.vhd:26
expect {run -json 1 us} \
    {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":1,"forces":0}}
expect {set hits} 3
expect {set now} 0
expect {exa /n} 0
expect {breakpoint list} {{id 3 file restart1.vhd line 26 hits 0}}

set hits 0
breakpoint add -command {
    incr ::hits
    if {$::hits == 2} { restart } else { run }
} restart1.vhd:27
expect {run 1 us} {}
expect {set now} 0
expect {set hits} 2
expect {breakpoint list} [list \
    {id 3 file restart1.vhd line 26 hits 0} \
    {id 4 file restart1.vhd line 27 hits 0}]

expect {restart -nobreakpoint -json} \
    {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":0,"forces":0}}
expect {breakpoint list} {}
run 40 ns
expect {exa /n} 4
expect {set kept} "a variable"
