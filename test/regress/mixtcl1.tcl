# Units bound to a component are found by the path of the instance

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run 32 ns

# With and without the name of the block for the module
foreach path {/u1 /u1/filt} {
    expect "examine $path/d1" 00100010
    expect "examine $path/D1" 00010001
    expect "examine $path/mem(1)" 00100010
    expect "examine $path/d1(1)" 1
    expect "examine $path/TOP $path/depth $path/w" {7 4 8}
    expect "examine \{$path/g\[1\]/c/t\}" 1
    expect "examine $path/always#17#3/n" 00000000000000000000000000000011
    expect "dict get \[describe $path/d1\] path" /u1/filt/d1
    expect "dict get \[describe \{$path/g\[1\]/c/\}\] kind" region
}
expect {examine /g(1)/u/d1 /g(1)/u/filt/d1} {0010 0010}

# The objects of an instance without the ports and generics of the module
expect {find objects /u1} \
    {/u1/dout /u1/clk /u1/din /u1/w /u1/filt/d1 /u1/filt/D1 /u1/filt/mem\
         /u1/filt/inv /u1/filt/count /u1/filt/depth /u1/filt/top\
         /u1/filt/always#17#3/n}
expect {find objects /u1/} [find objects /u1]
expect {find objects -kind port /u1} {/u1/dout /u1/clk /u1/din}
expect {find objects -kind port /u1/filt} \
    {/u1/filt/clk /u1/filt/din /u1/filt/dout}
expect {find objects -kind port /u1/*} \
    [concat [find objects -kind port /u1] \
         [list {/u1/filt/g[0]/c/b} {/u1/filt/g[0]/c/a} \
              {/u1/filt/g[1]/c/b} {/u1/filt/g[1]/c/a}]]
expect {find objects -kind port -r /u1} [find objects -kind port /u1/*]
expect {find objects -kind port /u1/filt/d*} {/u1/filt/din /u1/filt/dout}
expect {llength [examine -all /u1]} [llength [find objects /u1]]

# Ports of a module are bits
expect {find objects -value -kind port /u1/filt} \
    {/u1/filt/clk 0 /u1/filt/din 00110011 /u1/filt/dout 00010001}
expect {examine /u1/filt/din(0) /u2/same/clk /u2/same/same/clk} {1 0 0}
foreach {name type} {clk wire din {wire [7:0]} dout {logic [7:0]}} {
    expect "dict get \[describe /u1/filt/$name\] type" $type
}

# An instance and a signal with the name of the module: a path that is
# complete comes first
expect {examine /u2/only /u2/both /u2/same/both /u2/same/same/both} {1 0 0 1}
expect {examine /u2/same/deep /u2/same/same/deep} {0101 0101}
expect {find objects /u2} {/u2/clk /u2/same/only /u2/same/both}
expect {find objects /u2/same} \
    {/u2/same/clk /u2/same/only /u2/same/both}
expect {examine /u3/twin /u3/twin/twin} {110 110}
expect {find objects /u3/twin} {/u3/twin/clk /u3/twin/twin}

# Names that differ in case and escaped identifiers
expect {examine /u4/din} {'0'}
expect {examine /u4/DIN /u4/spell/DIN /u4/spell/din} {1 1 0}
expect {examine /u4/CLK} {error: cannot find name '/u4/CLK'}
expect {examine {/u4/\a+b } {/u4/a+b}} {0 0}

# The same for an entity, with a module inside
expect {examine /u5/cnt /U5/CNT /u5/inner/cnt} {10 10 10}
expect {examine /u5/p/v /u5/inner/p/v} {6 6}
expect {find objects /u5/p} /u5/inner/p/v
expect {find objects /u5} \
    {/u5/q /u5/clk /u5/inner/n /u5/inner/cnt /u5/inner/s/x /u5/inner/s/y\
         /u5/inner/p/v}
expect {examine /u5/s.x /u5/s/y} {'1' '0'}
expect {examine /u5/u/t /u5/inner/u/t /u5/u/cell2/t /u5/inner/u/cell2/t} \
    {0 0 0 0}
expect {find objects /u5/u} {/u5/inner/u/b /u5/inner/u/a /u5/inner/u/cell2/t}

# The reply has the paths that the path of the instance stands for
proc blocks {path} {
    regexp {^\{"v":1,(.*)"objects"} [find objects -json $path] - text
    return $text
}
expect {blocks /u1} {"region":"/u1/","block":"/u1/filt/",}
expect {blocks /u5/u/} {"region":"/u5/inner/u/","block":"/u5/inner/u/cell2/",}
expect {blocks {/u1/g[0]/c}} {"region":"/u1/filt/g[0]/c/",}
expect {blocks /u1/filt/} {}
expect {blocks /u2/same} {"child":"/u2/same/same/",}
expect {blocks /u2/same/same} {}
expect {blocks /} {}
expect {blocks /u1/d1} {}

expect {examine /u1/none} {error: cannot find name '/u1/none'}
expect {examine /u5/inner/inner/cnt} \
    {error: cannot find name '/u5/inner/inner/cnt'}
expect {find objects /u5/none} {error: cannot find name '/u5/none'}

# Forces and conditions
force /u1/d1 8'hf0
force /u1/filt/din 8'b1010zx01
force /u1/filt/dout(3) 1
expect {examine /u1/filt/d1 /u1/filt/din /u1/filt/dout(3)} \
    {11110000 1010zx01 1}
noforce /u1/filt/din
noforce /u1/filt/dout
noforce /u1/d1
expect {examine /u1/filt/din} 00110011

when {/u1/count = 5} {set ::hit [examine /u1/count]; stop}
run 1 us
expect {set ::hit} 00000000000000000000000000000101
restart
run 32 ns
expect {examine /u1/d1 /u5/cnt} {00100010 10}
