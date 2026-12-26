# Extended identifiers in conditions

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        error "$script returned '$actual' (expected '$expected')"
    }
}

proc hit {args} {
    global now log
    lappend log [concat [expr {$now / 1000000}] $args]
}

set log {}
when {/\Odd [x] $n\ = 5} {hit a}
when {\ODD [X] $n\ >= 5 and \v(1) x\(1)='1'} {hit b}
when {(not \v(1) x\ = "0101")} {hit c}
when {\r and s\.\f = 1\=9 && \r and s\/g /= 5} {hit d}
when {\a\\b\ < 2} {hit e}
when {\b /k\/\and\ = 8} {hit f}
when {\Odd [x] $n\'event} {hit g}

set src [dict get [describe -location /main/\\my\ var\\] file]
breakpoint add -condition {\my var\.\f = 1\ = 2} -command {hit h; run} $src:34

run 10 ns
expect {lsort $log} {{1 a} {1 b} {1 c} {1 g} {2 d} {2 e} {3 h} {4 f}}

# The names in the shell are the same
expect {examine {/\v(1) x\(0)} "/\\r and s\\.\\f = 1\\" "/\\a\\\\b\\"} \
    {'1' 9 1}
expect {llength [find signals {/\r and s\.*}]} 2
foreach name [find objects -kind signal -r /] {
    expect {when $name {}; list} {}
}

# Errors
expect {when {\nope [x]\ = 1} {}} {error: cannot find name '\nope [x]\'}
expect {when {\Odd [x] = 1} {}} {error: cannot find name '\Odd [x]'}
expect {when {\v(1) x\ (1) = '1'} {}} \
    {error: syntax error in condition at '(1) = '1''}
exit
