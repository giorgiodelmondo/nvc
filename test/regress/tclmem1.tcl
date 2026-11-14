# Elements of array signals: examine, force, deposit and readmem

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc expect_error {script expected} {
    if {![catch {uplevel 1 $script} msg]} {
        return -code error "$script did not fail"
    } elseif {![string match $expected $msg]} {
        return -code error "$script failed with '$msg' (expected '$expected')"
    }
}

# Not while stopped in a process
set log {}
breakpoint add -command {
    lappend ::log [catch {force /mem(1) X"01"} msg] $msg
    lappend ::log [catch {deposit /mem(1) X"01"} msg] $msg
    lappend ::log [catch {readmem tclmem1.hex /mem 4 7} msg] $msg
    breakpoint delete all
    run
} tclmem1.vhd:22

run 1 ns

expect {examine /mem(5)} {"00000000"}
expect {examine /bits(2)} {'0'}
expect_error {examine /mem(8)} {index 8 is out of range for '/mem'}
expect_error {examine /mem(1)(3)(0)} {cannot index '/mem(1)(3)'}
expect_error {examine /mem(x)} {invalid index in '/mem(x)'}
expect_error {examine /nothing(1)} {cannot find name '/nothing'}

# Force and release one element
force /mem(5) X"AB"
expect {examine /mem(5)} {"10101011"}
expect {examine /mem(4)} {"00000000"}
expect {force -json /mem(6) "11110000"} {{"v":1,"name":"/mem(6)","width":8}}
expect_error {force /mem(6) X"ABC"} {expected 8 elements for signal /mem(6)*}
noforce /mem(5)
expect_error {noforce /mem(5)} {signal /mem(5) is not forced}
expect {examine /mem(6)} {"11110000"}

# A deposit takes effect in the next delta cycle
expect {deposit -json /mem(2) X"5A"} {{"v":1,"name":"/mem(2)","width":8}}
expect {examine /mem(2)} {"00000000"}
deposit /bits(1) '1'
deposit /imem(9) 77
run 1 ns
expect {examine /mem(2)} {"01011010"}
expect {examine /bits} {"0010"}
expect {examine /imem(9)} {77}

# Load from a memory file
set f [open tclmem1.hex w]
puts $f "// comment\n01 /* two */ 02\n@6 0F_0\nFF"
close $f
expect {readmem tclmem1.hex /mem 4 7} {4}
expect_error {readmem tclmem1.hex /mem 0 1} \
    {tclmem1.hex:3: index 6 is outside the range 0 to 1}
expect_error {readmem nothing.hex /mem} {cannot open nothing.hex*}
run 1 ns
expect {examine /mem(4)} {"00000001"}
expect {examine /mem(5)} {"00000010"}
expect {examine /mem(6)} {"11110000"}   ;# Still forced
expect {examine /mem(7)} {"11111111"}

set f [open tclmem1.txt w]
puts $f "1\n0"
close $f
expect {readmem -json -binary tclmem1.txt /bits 3 2} \
    {{"v":1,"name":"/bits","words":2}}
expect_error {readmem tclmem1.hex /bits} \
    {tclmem1.hex:2: invalid word '02' for /bits}

set f [open tclmem1.ihex w]
puts $f "3e8 1 2"
close $f
expect {readmem tclmem1.ihex /imem 10 8} {3}
run 1 ns
expect {examine /bits} {"1010"}
expect {examine /imem(10) /imem(9) /imem(8) /imem(7)} {1000 1 2 0}

noforce *
run 1 ns
expect {examine /mem(6)} {"00000000"}

# Deposited elements stay until the driver writes them
run 10 ns
expect {examine /mem(2)} {"01011010"}
expect {examine /mem(3)} {"00110011"}
expect {examine /mem(5)} {"00000010"}
run 10 ns
expect {examine /mem(4)} {"01000100"}
expect {examine /mem(5)} {"00000010"}
run 10 ns
expect {examine /mem(4)} {"11111111"}
expect {examine /mem(5)} {"11111111"}
expect {examine /mem(2)} {"11111111"}

# The breakpoint at the start of the script stopped the writer process
set stopped "not allowed while the simulation is stopped in a process,\
             enter run to resume"
expect {set log} [list 1 $stopped 1 $stopped 1 $stopped]
