# Source locations of Verilog objects and instances in describe -location

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc where {name} {
    set d [describe -location $name]
    return "[file tail [dict get $d file]]:[dict get $d line]:[dict get $d column]"
}

proc region {name} {
    set d [describe -location $name]
    set r "[dict get $d unit] [dict get $d unit_line]"
    if {[dict exists $d inst_line]} {
        append r " [file tail [dict get $d inst_file]]:[dict get $d inst_line]"
    }
    return $r
}

expect {where /clk} descloc2.v:10:14
expect {where /q} descloc2.v:11:17
expect {where /k} descloc2.v:12:14
expect {where /u/clk} descloc2.v:1:27
expect {where /u/n} descloc2.v:2:8
expect {where /g/w} descloc2.v:18:12

expect {region /} {work.descloc2 9}
expect {region /u/} {work.descloc2_sub 1 descloc2.v:14}
expect {region /g/} {g 17 descloc2.v:17}

puts PASSED
