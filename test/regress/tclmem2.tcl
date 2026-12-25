# Words of Verilog memories: examine, force, deposit and readmem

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

run 1 ns

expect {examine /m(1) /m /r} \
    {00010001 xxxxxxxx00010001xxxxxxxxxxxxxxxx xxxxxxxx}
expect {examine {/m[1]}} 00010001

deposit /m(0) 8'hA5
force /m(3) X"3C"
deposit /r 1010
deposit /m(2) 1x0z1x0z
expect_error {deposit /m(2) 1x0z1x0z1} \
    {value '1x0z1x0z1' is not valid for /m(2) with 8 bits}
force /w(1) 10
expect {examine /w} 0110
noforce /w(1)
expect {examine /w} 01zz
deposit /w(1) 11
set f [open tclmem2.hex w]
puts $f "12 G4"
close $f
expect_error {readmem tclmem2.hex /m} \
    {tclmem2.hex:1: invalid word 'G4' for /m}

set f [open tclmem2.hex w]
puts $f "@3\nA\nB"
close $f
expect {readmem -json tclmem2.hex /d 2 5} {{"v":1,"name":"/d","words":2}}
expect_error {readmem tclmem2.hex /w} \
    {/w is not a Verilog memory variable with one unpacked dimension}

run 1 ns
expect {examine /m /d /r} \
    {10100101000100011x0z1x0z00111100 xxxx10111010xxxx 00001010}
expect {examine /w(1)} 11

# The design sees the new values, the forced word keeps its value
run 10 ns
expect {examine /m(2) /m(3)} {10011001 00111100}

# A variable keeps the forced value and a net goes back to its driver
force /r 11
noforce /r
force /w(0) 10
noforce /w(0)
run 1 ns
expect {examine /r /w(0)} {00000011 01}

expect {examine /x} 0.5
force /x -2.25e-3
expect {examine /x} -0.00225
noforce *
