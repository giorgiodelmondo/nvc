# Only the elements of an array that changed are in the live stream

proc changes {file} {
    set f [open $file r]
    set names {}
    set result {}
    set now {}
    foreach line [split [read $f] "\n"] {
        switch -glob -- $line {
            "V *" { dict set names [lindex $line 1] [lindex $line 5] }
            "#*"  { set now [string range $line 1 end] }
            "[0-9]* *" {
                if {$now ne "0"} {
                    lappend result $now [dict get $names [lindex $line 0]]
                }
            }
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

run 10 ns

expect {changes livemem1.lvw} \
    [list 1000000 states\[1\] 1000000 counts\[2\] \
         2000000 states\[3\] 2000000 counts\[0\] \
         3000000 states\[1\]]
