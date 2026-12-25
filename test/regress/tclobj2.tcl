# Parameters and procedure variables of a Verilog instance

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run

expect {find objects -value -kind parameter /uut} \
    {/uut/w 4 /uut/p 0101 /uut/name {"four"} /uut/r 2.5}
expect {find objects -value -r -kind localparam /} \
    {/uut/d 8 /uut/mask 0101xxxx {/uut/gen[0]/ten} 0 {/uut/gen[0]/g} 0\
         {/uut/gen[1]/ten} 10 {/uut/gen[1]/g} 1}
expect {examine -hex /uut/w /uut/p /uut/mask} {0x4 0x5 0101xxxx}
expect {examine -bin /uut/w} 00000000000000000000000000000100
expect {find objects -kind port -r /} {/uut/clk /uut/q}
expect {find objects -json /uut/q} \
    {{"v":1,"objects":[{"name":"q","path":"/uut/q","kind":"signal","mode":"out","type":"logic [3:0]","width":4,"ranges":["3:0"]}]}}
expect {find objects -json /uut/p} \
    {{"v":1,"objects":[{"name":"p","path":"/uut/p","kind":"parameter","type":"logic [3:0]","ranges":["3:0"]}]}}
expect {examine {/uut/q[1]} {/uut/mem[1][3]} {/uut/mem[1]}} {1 1 1001}
expect {examine {/uut/q[4]}} {error: index 4 is out of range for '/uut/q'}
expect {examine {/uut/q[1][0]}} {error: cannot index '/uut/q[1]'}
expect {find objects -json /uut/mem} \
    {{"v":1,"objects":[{"name":"mem","path":"/uut/mem","kind":"signal","mode":"internal","type":"logic [3:0] [0:1]","width":8,"ranges":["0:1","3:0"]}]}}

set vars [find objects -kind variable /uut]
expect {llength $vars} 6
set path [string range [lindex $vars 0] 0 end-1]
expect {set vars} \
    "${path}j ${path}k ${path}wide ${path}x ${path}i ${path}i#2"
expect {examine ${path}k} 00000000000000000000000000001010
expect {examine ${path}j} 00000000000000000000000000001100
expect {examine ${path}x} 5
expect {examine ${path}i} 00000000000000000000000000000011
expect {examine ${path}i#2} 00000000000000000000000000000101
expect {examine ${path}wide} "error: cannot display '${path}wide'"
expect {examine -all -json $path*} \
    {{"v":1,"now":100,"delta":0,"values":["00000000000000000000000000001100","00000000000000000000000000001010",null,"5","00000000000000000000000000000011","00000000000000000000000000000101"]}}
expect {dict get [describe /uut/w] kind} parameter
expect {dict get [describe -location /uut/d] line} 4
expect {examine /uut/w(0)} {error: cannot select an element of '/uut/w'}
