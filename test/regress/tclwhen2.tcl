# Errors in conditions and scripts, and commands that change the run

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

foreach {c msg} {
    {}                  {unexpected end of condition ''}
    {/count =}          {unexpected end of condition '/count ='}
    {(/clk = '1'}       {unexpected end of condition '(/clk = '1''}
    {/count = 1 2}      {syntax error in condition at '2'}
    {/count = 1 and}    {unexpected end of condition '/count = 1 and'}
    {/count = 1) }      {syntax error in condition at ') '}
    {and /clk}          {syntax error in condition at 'and /clk'}
    {"01" = /count}     {expected the name of an object before ' = /count'}
    {/nope = 1}         {cannot find name '/nope'}
    {/count = foo}      {'foo' is neither an object nor a value of '/count'}
    {/state = STOPPED}  {'STOPPED' is neither an object nor a value of '/state'}
    {/count = "01"}     {'/count' has 8 elements but the value 01 has 2}
    {/count = X"0Q"}    {cannot compare '/count' with X"0Q"}
    {/clk = '2'}        {cannot compare '/clk' with '2'}
    {/state}            {'/state' is not true or false, compare it with a value}
    {/limit'event}      {'/limit' is not a signal}
    {/hold = 5}         {the value 5 for '/hold' has no unit}
    {/hold = 5 parsec}  {invalid value 5 parsec for '/hold'}
    {/count = 5 ns}     {cannot compare '/count' with 5}
    {/mem = 1}          {cannot use '/mem' of type T_MEM in a condition}
    {/mem(9) = 1}       {index 9 is out of range for '/mem'}
    {/state = /count}   {cannot compare '/state' with /count}
    {/txt = 1}          {cannot compare '/txt' with 1}
} {
    expect {when $c {puts "not here"}} "error: $msg"
}
expect {when} {}
foreach cmd {{when -label x} {when -foo /clk} {when /clk {} {}}} {
    expect $cmd {error: syntax error, enter help when for usage}
}
foreach label {all 12 {}} {
    expect {when -label $label /clk} "error: invalid label '$label'"
}
expect {when -label x {/count = 1} {}} 1
expect {when -label x {/count = 2}} \
    {error: label 'x' is already used by condition 1}
expect {nowhen 2} {error: no condition '2'}
expect {nowhen y} {error: no condition 'y'}
expect {nowhen} {error: syntax error, enter help nowhen for usage}
expect {stop} {error: only allowed in the script of a condition}
nowhen x

# The simulation cannot run in a script
set log {}
when {/count = 1} {
    catch {run 10 ns} msg
    lappend log $msg
    catch {step} msg
    lappend log $msg
}
expect {run 10 ns} {}
expect {set log} [lrepeat 2 {not allowed in the script of a condition}]
nowhen all

# Conditions and breakpoints added by a script, which may also delete the
# condition it belongs to
when {/count = 2} {
    lappend log [when {/count = 3} {lappend log three; nowhen all; stop}]
    breakpoint add 21 ns
    nowhen 3
}
set log {}
expect {run 100 ns} {breakpoint 5 at 21000000 fs}
expect {run -json 100 ns} \
    {{"v":1,"now":25000000,"delta":1,"status":"breakpoint","breakpoint":{"id":4,"time":25000000,"when":"/count = 3"}}}
expect {set log} {4 three}
expect {when} {}

# A time breakpoint is left for the next run when a condition stops at the
# same time
breakpoint add 35 ns
when {/count = 4}
expect {run 100 ns} {breakpoint 7 at 35000000 fs when /count = 4}
expect {run 100 ns} {breakpoint 6 at 35000000 fs}
nowhen all

# Restart ends the run
when {/count = 6} {restart; incr restarts}
set restarts 0
expect {run -json 100 ns} \
    {{"v":1,"now":0,"delta":0,"status":"restarted","breakpoints":1,"forces":0}}
expect {set restarts} 1
expect {examine /count} {"00000000"}
expect {run 20 ns} {}
expect {dict get [lindex [when] 0] hits} 0
nowhen all

# The result of an earlier command is not lost and variables are global
proc wrap {} {
    set local 1
    when {/count = 3} {set local 2; return early}
    run 10 ns
    return $local
}
expect {wrap} 1
expect {set local} 2
nowhen all

# A script that fails ends the run
when {/count = 5} {error oops}
expect {run 100 ns} {breakpoint 10 at 45000000 fs when /count = 5}
