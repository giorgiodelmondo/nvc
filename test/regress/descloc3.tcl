# Source locations in a VHDL design with a Verilog instance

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

# The component instance stands for the Verilog module bound to it
expect {region /u/} {work.descloc3_mod 1 descloc3.vhd:16}
expect {where /u/clk} descloc3.vhd:9:16
expect {region /u/descloc3_mod/} {work.descloc3_mod 1 descloc3.vhd:16}
expect {where /u/descloc3_mod/clk} descloc3.v:1:27
expect {where /u/descloc3_mod/w} descloc3.v:2:8

puts PASSED
