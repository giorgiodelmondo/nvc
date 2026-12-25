# Scripts that run when a condition over signals becomes true

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

set log {}

# Without a script the run ends in the delta cycle after the clock edge
expect {when -json {/count > 2 and /state = BUSY}} \
    {{"v":1,"id":1,"condition":"/count > 2 and /state = BUSY","true":false}}
expect {run -json 100 ns} \
    {{"v":1,"now":25000000,"delta":1,"status":"breakpoint","breakpoint":{"id":1,"time":25000000,"when":"/count > 2 and /state = BUSY"}}}
expect {examine /count} {"00000011"}

# Only again after it was false
expect {run 30 ns} {breakpoint 1 at 45000000 fs when /count > 2 and /state = BUSY}
expect {when} {{id 1 condition {/count > 2 and /state = BUSY} hits 2}}
expect {nowhen -json 1} {{"v":1,"deleted":1}}
expect {when -json} {{"v":1,"whens":[]}}

# All conditions are checked before the first script, which run in the
# order of the identifiers
restart
expect {when {/count == 2} {lappend log "a $now $deltas"}} 2
expect {when -label b {/count = "00000010"} {lappend log b; nowhen b}} 3
expect {when {/count = X"02"} {lappend log c}} 4
expect {when {/glitch'event and /glitch = '1'} {incr glitches}} 5
set glitches 0
expect {run 40 ns} {}
expect {set log} {{a 15000000 1} b c}
expect {set glitches} 4
expect {llength [when]} 3
expect {nowhen -json all} {{"v":1,"deleted":3}}

# Values that are true for one delta cycle, time steps and stop
restart
when {/glitch = '1'} {lappend log [examine /glitch]; stop; lappend log $now}
set log {}
expect {run -json 100 ns} \
    {{"v":1,"now":5000000,"delta":1,"status":"breakpoint","breakpoint":{"id":6,"time":5000000,"when":"/glitch = '1'"}}}
expect {set log} {'1' 5000000}
expect {examine /glitch /clk} {'1' '1'}
expect {step -json} {{"v":1,"now":5000000,"delta":2,"status":"paused"}}
expect {examine /glitch} {'0'}
expect {step} {}
expect {step -time} {}
expect {step -time} {breakpoint 6 at 15000000 fs when /glitch = '1'}
nowhen all

# Processes see a forced value in the next delta cycle
restart
when {/count = 1} {force /en '0'; lappend log $deltas [examine /en]}
when {not /en} {lappend log $deltas [examine /en]}
set log {}
expect {run 50 ns} {}
expect {examine /count /seen} {{"00000001"} 2}
expect {set log} {1 '0' 2 '0'}
noforce /en
nowhen all

# Conditions are kept by restart, which starts to count again
restart
when -label k {/count >= 3} {incr kept}
set kept 0
run 100 ns
restart
expect {when -json} \
    {{"v":1,"whens":[{"id":9,"label":"k","condition":"/count >= 3","script":"incr kept","hits":0}]}}
run 100 ns
expect {set kept} 2
expect {breakpoint list -json} \
    {{"v":1,"breakpoints":[],"whens":[{"id":9,"label":"k","condition":"/count >= 3","script":"incr kept","hits":1}]}}
expect {breakpoint list} \
    {{id 9 label k condition {/count >= 3} script {incr kept} hits 1}}
expect {breakpoint delete 9} {}
when {/clk}
restart -nobreakpoint
expect {when} {}
expect {breakpoint list -json} {{"v":1,"breakpoints":[]}}

# Kinds of values
set hits {}
foreach c {
    {/diff < 0} {/diff = -2} {/diff = "1110"} {/count > /limit}
    {/mem(1) = X"04"} {/mem(1)(2) = '1'} {/level > 1.2} {/level >= 2}
    {/ok} {/ok = true} {!/ok && /count == 5} {(/count = 1 or /count = 3)}
    {/state=done} {/state != BUSY and /count /= 0} {/hold = 5 ns and /ok}
    {/hold < 0.1 us && /ok} {/txt = "ab" and /ok} {/count == 8'h06}
    {/clk'event and /count = 7} {/count(0) = 1 and not (/count < 7)}
    {/count = 2_0} {/state = /state and /ok}
} {
    if {[catch {when $c "lappend hits \[expr {\$now / 1000000}\]"} msg]} {
        lappend hits $msg
    }
}
run 100 ns
expect {set hits} \
    [list {'2_0' is neither an object nor a value of '/count'} \
         5 25 25 25 35 35 35 35 35 35 45 45 45 55 55 55 55 55 55 55 65 70 \
         75 75 75 85]
