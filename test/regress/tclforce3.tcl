# Run without a time ends once the design no longer reacts to the forced
# clock but not before

proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run 12 ns
force /clk '0' 0 '1' {1 ns} '0' {3 ns} -repeat {10 ns}
force /quiet '1' {4 ns}
run
expect {examine /count} 3
expect {expr {$now >= 33000000 && $now <= 45000000}} 1

# Nothing left to do
set end $now
expect {run -json} "{\"v\":1,\"now\":$end,\"delta\":0,\"status\":\"finished\"}"

# A run with a time gives the edges up to that time
expect {run -json 100 ns} "{\"v\":1,\"now\":[expr {$end + 100000000}],\"delta\":0,\"status\":\"finished\"}"

force
puts "end $now"
