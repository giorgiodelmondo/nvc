# Select the signals in the live waveform stream with log and nolog

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

# Records written since the last call
proc records {} {
    global file pos
    set f [open $file r]
    seek $f $pos
    set result [split [string trim [read $f]] "\n"]
    set pos [tell $f]
    close $f
    return $result
}

proc var {name} {
    global vars
    return [dict get $vars $name]
}

proc bits {n} {
    return [format %032b $n]
}

set file wavelog1.lvw
set pos 0
set defs [records]
set scope {}
foreach line $defs {
    switch -glob -- $line {
        "S *" { lappend scope [lindex $line 2] }
        "U"   { set scope [lrange $scope 0 end-1] }
        "V *" { dict set vars [join [concat $scope [lindex $line 5]] .] \
                    [lindex $line 1] }
    }
}

# Every signal is defined but nothing is recorded
set nvars [llength [lsort -unique [dict values $vars]]]
expect {lrange $defs end-1 end} [list E "W 1 $nvars 0"]
expect {log -status} none
expect {log} {}

# Pattern, count and names of the logged signals: the ports are aliases of
# the signal CLK
foreach {pattern count names} {
    /q         1 {/q}
    q          1 {/q}
    /Q         1 {/q}
    /nope      0 {}
    /mem(2)    1 {/mem}
    /m*        1 {/mem}
    /arr       4 {/arr(1)/a /arr(1)/b /arr(2)/a /arr(2)/b}
    /arr(1)    2 {/arr(1)/a /arr(1)/b}
    /arr*/a    2 {/arr(1)/a /arr(2)/a}
    .arr(2).b  1 {/arr(2)/b}
    /u1        5 {/clk /u1/q /u1/n /u1/clk /u1/r/a /u1/r/b /u2/clk
                  /u2/sub/clk}
    /u1/n      1 {/u1/n}
    /u2/n      1 {/u2/sub/n}
    /u?/n      2 {/u1/n /u2/sub/n}
    /u?/r/*    4 {/u1/r/a /u1/r/b /u2/sub/r/a /u2/sub/r/b}
    {-r /n*}   2 {/u1/n /u2/sub/n}
    {-r /*/a}  4 {/arr(1)/a /arr(2)/a /u1/r/a /u2/sub/r/a}
    {-r u1}    5 {/clk /u1/q /u1/n /u1/clk /u1/r/a /u1/r/b /u2/clk
                  /u2/sub/clk}
    {-- /u1/r /u1/r/a}  2 {/u1/r/a /u1/r/b}
    /work.wavelog1_pack 1 {/work.wavelog1_pack/total}
    /work.wavelog1_pack/t* 1 {/work.wavelog1_pack/total}
} {
    expect {log {*}$pattern} $count
    expect {log} [concat {*}[split $names "\n"]]
    expect {log -status} [expr {$count > 0 ? "some" : "none"}]
    nolog -r /*
    expect {log -status} none
}

expect {log /*} 7
nolog -r /*
set all [log -r *]
expect {log -status} all
expect {llength [log]} $all
expect {nolog -r /*} $all
expect {examine /work.wavelog1_pack/total} 0

foreach cmd {{log -r} {nolog} {nolog -r} {log -foo /q} {log -status /q}} {
    if {![catch $cmd msg] || ![string match "syntax error*" $msg]} {
        error "no error for $cmd"
    }
}

expect {log -json /q} \
    {{"v":1,"now":0,"delta":0,"count":1,"recording":"some"}}
expect {log -json} \
    {{"v":1,"now":0,"delta":0,"recording":"some","names":["/q"]}}
expect {nolog -json /q} \
    {{"v":1,"now":0,"delta":0,"count":1,"recording":"none"}}

# The signals above are recorded until the end of the time step
run 1 ns
set recs [records]
expect {lrange $recs end-1 end} [list "W 1 $nvars 0" "#1000000"]

log /u1/n
set n [var wavelog1.u1.n]
expect {records} [list "W $n 1 1" "$n L [bits 0]"]
run 11 ns
expect {records} [list "#5000000" "$n L [bits 1]" "#12000000"]

# No signal is recorded twice and the present values come first
expect {log /u1/n} 1
expect {records} {}
log /q /clk
set q [var wavelog1.q]
set clk [var wavelog1.clk]
expect {records} [list "W $clk 2 1" "$clk L 0" "$q L [bits 0]"]
nolog /u1/n
expect {records} [list "W $n 1 0"]
run 10 ns
expect {records} [list "#15000000" "$clk L 1" "$q L [bits 1]" \
                      "#20000000" "$clk L 0" "#22000000"]

# A change made before nolog at the same time is recorded
force /q 42
nolog /q
expect {log} {/clk /u1/clk /u2/clk /u2/sub/clk}
run 1 ns
expect {records} [list "$q L [bits 42]" "W $q 1 0" "#23000000"]
noforce /q

# A name of an alias stands for the signal
nolog /u2/clk
expect {log -status} none
run 10 ns
expect {records} [list "W $clk 1 0" "#33000000"]

# The variables of an array are written together
log /mem
set m [var {wavelog1.mem[0]}]
expect {lindex [records] 0} "W $m 4 1"
nolog /mem

# Logged signals survive a restart
log /u1/n
nolog -r /u2
records
restart
expect {log} {/u1/n}
set recs [records]
set base [lindex $recs 0 1]
expect {lindex $recs 0} "R $nvars"
expect {lrange $recs 1 end} [list \
    "W [expr {1 + $base}] [expr {$n - 1}] 0" \
    "W [expr {$n + 1 + $base}] [expr {$nvars - $n}] 0" \
    "#0" "[expr {$n + $base}] L [bits 0]"]
run 7 ns
expect {records} \
    [list "#5000000" "[expr {$n + $base}] L [bits 1]" "#7000000"]
