# Paths of the elements of arrays of records

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run 1 ns

# Every signal has a path of its own that leads back to it
set all [find signals -r /*]
if {[llength $all] != [llength [lsort -unique $all]]} {
    error "paths are not unique: $all"
}
foreach name $all {
    expect {dict get [describe $name] path} $name
}
expect {find objects -r -kind signal /} $all

expect {find objects /ra} {/ra(0)/x /ra(0)/v /ra(1)/x /ra(1)/v}
expect {find regions /ra*} {/ra/ /ra(0)/ /ra(1)/}
expect {find signals /na*} \
    {/na(-1)/n /na(-1)/a(1)/x /na(-1)/a(1)/v /na(-1)/a(0)/x /na(-1)/a(0)/v\
         /na(0)/n /na(0)/a(1)/x /na(0)/a(1)/v /na(0)/a(0)/x /na(0)/a(0)/v}
expect {find signals /m*x} {/m(0,2)/x /m(0,1)/x /m(1,2)/x /m(1,1)/x}
expect {find signals /e*x} {/e(0)/x /e(1)/x /e(2)/x}
expect {find signals /aa*x} {/aa(4)(0)/x /aa(4)(1)/x /aa(5)(0)/x /aa(5)(1)/x}
expect {find signals /u*} \
    {/u(3)/s /u(3)/r(5)/x /u(3)/r(5)/v /u(3)/r(6)/x /u(3)/r(6)/v\
         /u(2)/s /u(2)/r(5)/x /u(2)/r(5)/v /u(2)/r(6)/x /u(2)/r(6)/v}

# As printed, in VHDL and as in the waveform
expect {examine /ra(0)/x /ra(0).x {/ra[0]/x} {/ra[0].x} /RA(0).X} \
    {'0' '0' '0' '0' '0'}
expect {examine /ra(1).x /ra(1).v /ra(1).v(1) {/ra(1)/v[0]}} \
    {'1' {"0010"} '1' '0'}
expect {examine /na(-1).a(1).x /na(0).a(0).v /na(0).n} {'1' {"1001"} 42}
expect {examine {/m(0, 2).x} /m(1,1)/v} {'0' {"1100"}}
expect {examine /e(green).x /e(1).x /e(GREEN)/x /e(blue).x} {'1' '1' '1' 'U'}
expect {examine /aa(4)(1).x /aa(5)(0).x {/aa[5][0]/x}} {'0' '1' '1'}
expect {examine /u(3).s /u(2).r(6).v} {{"010"} {"0011"}}
expect {examine /g(0)/gr(7).x /g(1)/gr(7).v /g(1)/gr(8).v /g(1)/no.n} \
    {'1' {"UUUU"} {"0110"} 3}
expect {examine /g(1)/s/loc(3).x /g(1)/s/loc(4).x /g(0)/s/loc(3).x} \
    {'1' '0' '0'}
expect {examine /b/o1(11).x /b/o1(12).v /b/o2.a(1).x /b/o2.a(0).x} \
    {'0' {"0110"} '1' 'Z'}
expect {examine /p/v(2).x} '1'

expect {find objects -value /ra(1)} {/ra(1)/x '1' /ra(1)/v {"0010"}}
expect {find objects {/ra[1].*}} {/ra(1)/x /ra(1)/v}
expect {find signals /na(0).a(1).*} {/na(0)/a(1)/x /na(0)/a(1)/v}
expect {dict get [describe -location /ra(1).x] line} 61
expect {dict get [describe /ra(1)/] name} ra(1)

# Forces and conditions only apply to one element
set hits {}
when {/ra(1).x = '0' and /ra(0)/v = "1111"} {lappend hits $now}
force /ra(1).x '0'
force /ra(0).v "1111"
force /ra(1).v(3) '1'
expect {force} {}
run 1 ns
expect {examine -all /ra} {'0' {"1111"} '0' {"1010"}}
expect {set hits} 1000000
restart
expect {noforce /ra(1)/x} {}
run 1 ns
expect {examine -all /ra} {'0' {"1111"} '1' {"1010"}}
noforce /ra(0).v
run 1 ns
expect {examine -all /ra} {'0' {"0001"} '1' {"1010"}}

# Errors
expect {examine /ra(2).x} {error: cannot find name '/ra(2).x'}
expect {examine /ra(0).y} {error: cannot find name '/ra(0).y'}
expect {examine /ra(0).v(4)} {error: index 4 is out of range for '/ra(0).v'}
expect {examine /ra(0} {error: cannot find name '/ra'}
expect {examine /e(pink).x} {error: cannot find name '/e(pink).x'}
expect {examine /c.x} {error: cannot find name '/c.x'}
expect {examine /m(0).x} {error: cannot find name '/m(0).x'}
