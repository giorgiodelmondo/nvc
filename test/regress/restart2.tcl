# A restart starts the live waveform stream again at time zero

proc records {file pattern} {
    set f [open $file r]
    set result {}
    foreach line [split [read $f] "\n"] {
        if {[regexp $pattern $line]} {
            lappend result $line
        }
    }
    close $f
    return [join $result ", "]
}

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

set values {^(#|R |[0-9])}

run 15 ns
expect {records restart2.lvw $values} \
    "#0, 1 L 0, 2 R 0.5, #10000000, 1 L 1, 2 R 1.5, #15000000"

# The variables are not defined again, value records give them new
# handles after the restart record
restart
expect {records restart2.lvw $values} \
    [join {"#0, 1 L 0, 2 R 0.5, #10000000, 1 L 1, 2 R 1.5, #15000000"
        "R 2, #0, 3 L 0, 4 R 0.5"} ", "]

run 12 ns
restart
run
expect {records restart2.lvw $values} \
    [join {"#0, 1 L 0, 2 R 0.5, #10000000, 1 L 1, 2 R 1.5, #15000000"
        "R 2, #0, 3 L 0, 4 R 0.5, #10000000, 3 L 1, 4 R 1.5, #12000000"
        "R 4, #0, 5 L 0, 6 R 0.5, #10000000, 5 L 1, 6 R 1.5, #20000000"
        "5 L 0"} ", "]

expect {records restart2.lvw {^(V |S |U$|E$)}} \
    "S 12 restart2, V 1 23 1 L x, V 2 3 0 R r, U, E"
