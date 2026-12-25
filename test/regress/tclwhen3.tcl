# Conditions with Verilog objects

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

set log {}
foreach {name c} {
    a {/uut/q == 4'b0011}
    b {/uut/q == 0011}
    c {/uut/q == 3 && /uut/w == 4}
    d {/uut/st == ERR}
    e {/uut/mem[2] == 8'hA2}
    f {/uut/mem[2] == 8'hxx or /uut/mem[3] > 8'd0}
    g {/uut/diff < 0}
    h {/uut/diff == -2}
    i {/uut/diff == 4'he}
    j {/uut/diff == 4'sb1110 and /uut/r > 2 and /uut/p == 5}
    k {/uut/total >= 12}
    l {/uut/clk'event and /clk and /q[3]}
} {
    when -label $name $c "lappend log $name \$now"
}
expect {when -json {/uut/mem[2]==8'bxxxxxxxx}} \
    {{"v":1,"id":13,"condition":"/uut/mem[2]==8'bxxxxxxxx","true":true}}
nowhen 13

expect {run} {}
expect {set log} {a 25 b 25 c 25 e 25 g 25 d 35 f 35 h 35 i 35 j 35 k 35\
                      l 85 l 95}
nowhen all

# Bits of a vector
expect {examine {/q[3]} {/uut/mem[1][0]} {/uut/total[1]}} {1 1 1}
expect {examine {/q[4]}} {error: index 4 is out of range for '/q'}
expect {examine {/q[3][0]}} {error: cannot index '/q[3]'}

expect {when {/uut/st == NOPE}} \
    {error: 'NOPE' is neither an object nor a value of '/uut/st'}
expect {when {/uut/q == 4'q}} {error: cannot compare '/uut/q' with 4'q}

# Names in the condition of a breakpoint
restart
expect {breakpoint add -condition {nope == 1} tclwhen3.sv:16} \
    {error: cannot find name 'nope'}
expect {breakpoint add -condition {wide == 1} tclwhen3.sv:16} \
    {error: cannot use '/uut/always#11#3/wide' in a condition}
