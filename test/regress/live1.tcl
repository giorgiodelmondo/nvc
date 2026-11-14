# Port modes in the live waveform stream

proc read_modes {file} {
    set f [open $file r]
    set scope {}
    set result {}
    foreach line [split [read $f] "\n"] {
        switch -glob -- $line {
            "S *" { lappend scope [lindex $line 2] }
            "U"   { set scope [lrange $scope 0 end-1] }
            "V *" { set name [join [concat $scope [lindex $line 5]] .] }
            "D *" { lappend result $name [lindex $line 1] }
            "E"   { break }
        }
    }
    close $f
    return $result
}

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

set modes [read_modes live1.lvw]

expect {dict get $modes live1.i} internal
expect {dict get $modes live1.uut.i} in
expect {dict get $modes live1.uut.o} out
expect {dict get $modes live1.uut.io} inout
expect {dict get $modes live1.uut.b} buffer
expect {dict get $modes live1.uut.s} internal

# Verilog ports
expect {dict get $modes live1.vlog.i} in
expect {dict get $modes live1.vlog.o} out
expect {dict get $modes live1.vlog.w} internal
