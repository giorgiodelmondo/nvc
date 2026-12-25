# Ports connected to a part of a signal stand for that part only

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

expect {examine /s} {"10100101"}
expect {examine /uut/v} {"0101"}
expect {examine /uut/b} {'1'}
expect {examine /uut/u} {"010"}
expect {examine /uut/v(2)} {'1'}
expect {dict get [describe /uut/b] type} BIT

run 1 ns
force /uut/b '0'
expect {examine /s} {"00100101"}
expect {force -json /uut/v X"E"} {{"v":1,"name":"/uut/v","width":4}}
expect {examine /s} {"00101110"}
expect {catch {force /uut/b "00"}} 1
expect {catch {force /uut/v "00000000"}} 1

noforce /uut/b
expect {examine /s /uut/v} {{"10101110"} {"1110"}}
expect {catch {noforce /uut/b}} 1
expect {force -json} \
    {{"v":1,"forces":[{"name":"/s(3)","value":"'1'"},{"name":"/s(2)","value":"'1'"},{"name":"/s(1)","value":"'1'"},{"name":"/s(0)","value":"'0'"},{"name":"/uut/v","value":"\"1110\""}]}}

# Values at later times belong to the same part
noforce /uut/v
force /uut/v {"1111"} {1 ns} {"0000"} {2 ns}
run 1 ns
expect {examine /s} {"10101111"}
run 1 ns
expect {examine /s} {"10100000"}

restart
expect {examine /s} {"10100101"}
run 1 ns
expect {examine /s} {"10101111"}
expect {examine /uut/v} {"1111"}
