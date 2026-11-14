proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc mode {name} {
    set reply [describe -json $name]
    if {![regexp {"mode":"([a-z]+)"} $reply -> m]} {
        return -code error "no mode in '$reply'"
    }
    return $m
}

# Signals declared in a region are internal
expect {mode /i} internal
expect {mode /r/x} internal
expect {mode /uut/s} internal

# Ports have their mode, collapsed ones too
expect {mode /uut/i} in
expect {mode /uut/o} out
expect {mode /uut/io} inout
expect {mode /uut/b} buffer
expect {mode /uut/l} linkage

# Record elements have the mode of the port
expect {mode /uut/ro/x} out
expect {mode /uut/ro/y} out

expect {describe -json /uut/i /uut/ro/y} \
    {{"v":1,"objects":[{"name":"i","path":"/uut/i","kind":"signal","type":"BIT","mode":"in"},{"name":"y","path":"/uut/ro/y","kind":"signal","type":"INTEGER","mode":"out"}]}}

# The plain text reply is unchanged
expect {describe /uut/o} {name o path /uut/o kind signal type BIT}
