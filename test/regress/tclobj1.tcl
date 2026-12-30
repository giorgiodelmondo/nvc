# Generics, constants and variables of an instance and their values

proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

run 27 ns

expect {find objects /uut} \
    {/uut/q /uut/state /uut/cnt /uut/clk /uut/rec/a /uut/rec/b /uut/width\
         /uut/name /uut/rate /uut/delay /uut/depth /uut/tab /uut/cost\
         /uut/total /uut/reg/k /uut/reg/n /uut/reg/r /uut/reg/m /uut/reg/rs\
         /uut/reg/u /uut/reg/p}
expect {find objects /uut/} [find objects /uut]
expect {find objects /uut/*} [find objects /uut]
expect {find objects -kind generic,constant /uut} \
    {/uut/width /uut/name /uut/rate /uut/delay /uut/depth /uut/tab /uut/cost\
         /uut/reg/k}
expect {find objects -kind port -r /} {/uut/q /uut/clk}
expect {find objects /uut/*t*} \
    {/uut/state /uut/cnt /uut/width /uut/rate /uut/depth /uut/tab\
         /uut/cost /uut/total}
expect {find objects /} {/clk /q}
expect {find objects -r -kind generic /} \
    {/uut/width /uut/name /uut/rate /uut/delay /g(0)/i /g(1)/i}
expect {find objects /uut/reg/n} /uut/reg/n
expect {find objects /uut/nothing*} {}
expect {find objects -value /uut/reg} \
    {/uut/reg/k 9 /uut/reg/n 3 /uut/reg/r {(a => 6, b => "01")}\
         /uut/reg/m {("1111", "1111", "1111")}\
         /uut/reg/rs {((a => 1, b => "00"), (a => 2, b => "11"))}\
         /uut/reg/u {"0010"} /uut/reg/p {}}

expect {find objects -json -value -kind signal /} \
    {{"v":1,"now":25000000,"delta":2,"objects":[{"name":"clk","path":"/clk","kind":"signal","mode":"internal","type":"STD_LOGIC","width":1,"value":"'1'"},{"name":"q","path":"/q","kind":"signal","mode":"internal","type":"UNSIGNED","width":4,"ranges":["3 downto 0"],"value":"\"0011\""}]}}
expect {find objects -json /uut/tab} \
    {{"v":1,"objects":[{"name":"tab","path":"/uut/tab","kind":"constant","type":"T_INTS","ranges":["0 to 2"]}]}}
expect {find objects -json /uut/cost} \
    {{"v":1,"objects":[{"name":"cost","path":"/uut/cost","kind":"constant","type":"T_PER_STATE","ranges":["idle to done"]}]}}
expect {find objects -json /uut/total} \
    {{"v":1,"objects":[{"name":"total","path":"/uut/total","kind":"variable","type":"INTEGER","shared":true}]}}
expect {find objects -json /uut/reg/m} \
    {{"v":1,"objects":[{"name":"m","path":"/uut/reg/m","kind":"variable","type":"T_RAM","ranges":["0 to 2","3 downto 0"],"process":"reg"}]}}

expect {examine -all -json /uut} \
    {{"v":1,"now":25000000,"delta":2,"values":["\"0011\"","BUSY","\"0011\"","'1'","3","\"10\"","4","\"four\"","1.5","5000000 FS","8","(10, 20, 30)","(1, 2, 3)","80","9","3","(a => 6, b => \"01\")","(\"1111\", \"1111\", \"1111\")","((a => 1, b => \"00\"), (a => 2, b => \"11\"))","\"0010\"",null]}}
expect {examine -all -hex /uut/reg/n} 0x3
expect {examine -all -limit 10 /uut/reg/m} {{("1111", "1111", ...}}
expect {llength [examine -all -r /]} [llength [find objects -r /]]

expect {examine /uut/width /uut/reg/n} {4 3}
expect {examine -json /uut/total} \
    {{"v":1,"values":[{"name":"/uut/total","value":"80"}]}}
expect {examine /uut/tab(2)} 30
expect {examine /uut/reg/r.a} 6
expect {examine /uut/reg/r.b(0)} {'1'}
expect {examine /uut/reg/rs(1).b} {"00"}
expect {examine /uut/reg/m(2)(3)} {'1'}
expect {dict get [describe /uut/reg/k] kind} constant
expect {dict get [describe -location /uut/reg/n] line} 41

# Same objects and positions after a restart
restart
expect {examine /uut/reg/n} 0
expect {examine /uut/total} 77
run 7 ns
expect {examine /uut/reg/n} 1

# Errors
expect {examine /uut/nope} {error: cannot find name '/uut/nope'}
expect {examine /uut/reg} {error: cannot find name '/uut/reg'}
expect {examine /uut/reg/p} {error: cannot display type LINE}
expect {examine /uut/tab(3)} \
    {error: index 3 is out of range for '/uut/tab'}
expect {examine /uut/tab(x)} {error: invalid index in '/uut/tab(x)'}
expect {examine /uut/width(0)} {error: cannot index '/uut/width'}
expect {examine /uut/reg/r.c} {error: '/uut/reg/r' has no field 'c'}
expect {force /uut/width 1} {error: '/uut/width' is not a signal}
expect {find objects /nope} {error: cannot find name '/nope'}
expect {find objects {}} {error: cannot find name ''}
foreach cmd {{find objects} {find objects -kind foo /}
    {find objects -kind signal, /} {find objects -limit -1 /}
    {find objects -radix foo /} {find objects / /}} {
    expect $cmd {error: syntax error, enter help find for usage}
}
foreach cmd {{examine -all} {examine -r /uut/cnt} {examine -all / /}} {
    expect $cmd {error: syntax error, enter help examine for usage}
}
