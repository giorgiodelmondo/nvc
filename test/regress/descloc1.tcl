# Source locations in the reply of describe -location

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

# File name without directory, line and column of the declaration
proc where {name} {
    set d [describe -location $name]
    return "[file tail [dict get $d file]]:[dict get $d line]:[dict get $d column]"
}

# Design unit, its first line and the line of the instance
proc region {name} {
    set d [describe -location $name]
    set r "[dict get $d unit] [dict get $d unit_line]"
    if {[dict exists $d inst_line]} {
        append r " [file tail [dict get $d inst_file]]:[dict get $d inst_line]"
    }
    return $r
}

expect {where /clk} descloc1.vhd:49:12
expect {where /uut/r} descloc1.vhd:13:12
expect {where /uut/g(1)/t} descloc1.vhd:30:16
expect {where /b/inner} descloc1.vhd:62:16

# A port collapsed into the signal of the parent has the port declaration
expect {where /uut/clk} descloc1.vhd:3:12
expect {where /uut/d} descloc1.vhd:4:12
expect {where /uut/q} descloc1.vhd:5:12

# Seen through a component the ports are those of the component
expect {where /u2/clk} descloc1.vhd:44:16

# Record elements belong to the record signal
expect {where /uut/pair/} descloc1.vhd:14:12
expect {where /uut/pair/y} descloc1.vhd:14:12

# Generics, constants and variables of processes
expect {where /uut/width} descloc1.vhd:2:15
expect {where /uut/zero} descloc1.vhd:15:14
expect {where /uut/reg/count} descloc1.vhd:18:18
expect {dict get [describe /uut/width] kind} generic
expect {dict get [describe /uut/zero] kind} constant
expect {dict get [describe /uut/reg/count] kind} variable
expect {dict get [describe /uut/reg/count] type} NATURAL

# Regions: the top level has no instance
expect {region /} {work.descloc1(test) 41}
expect {region /uut/} {work.descloc1_sub(rtl) 8 descloc1.vhd:53}
expect {region /u2/} {work.descloc1_sub(rtl) 8 descloc1.vhd:57}
expect {region /uut/g(0)/} {g 29 descloc1.vhd:29}
expect {region /b/} {b 61 descloc1.vhd:61}

# JSON reply
set reply [describe -json -location /uut/clk]
if {![regexp {,"file":"[^"]*descloc1.vhd","line":"3","column":"12"\}\]\}$} $reply]} {
    error "unexpected reply $reply"
}

# Without the option nothing changes
expect {describe /uut/clk} {name clk path /uut/clk kind signal type BIT}
expect {describe -json /uut/} \
    {{"v":1,"objects":[{"name":"uut","path":"/uut/","kind":"region"}]}}

# Names that are neither objects nor declarations
if {![catch {describe /uut/nothing}]} { error "describe /uut/nothing" }
if {![catch {describe /uut/reg/nothing}]} { error "describe /uut/reg/nothing" }
if {![catch {describe /nowhere/reg/count}]} { error "describe /nowhere/reg/count" }
