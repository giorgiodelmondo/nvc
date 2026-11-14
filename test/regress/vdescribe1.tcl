# Verilog nets and variables in the reply of describe

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc type_of {name} {
    return [dict get [describe $name] type]
}

expect {type_of /r} logic
expect {type_of /y} {wire [3:0]}
expect {type_of /t} {tri1 [7:0]}
expect {type_of /mem} {logic [7:0] [0:3]}
expect {type_of /k} integer
expect {type_of /x} real
expect {type_of /u/n} wire

expect {describe -json /u/n} \
    {{"v":1,"objects":[{"name":"n","path":"/u/n","kind":"signal","type":"wire","mode":"internal"}]}}

puts PASSED
