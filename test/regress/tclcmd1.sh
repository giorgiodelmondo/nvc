set -e

# Replies of the shell commands, most of them to wrong or unusual arguments

R=$TESTDIR/regress
cp $R/tclcmd1.vhd $R/tclcmd1.sv .

cat > check.tcl <<'EOF'
set f [open $env(COMMANDS)]
set lines [split [read $f] \n]
close $f
foreach l $lines {
    set l [string trimright $l \r]
    if {$l ne ""} {
        set rc [catch {uplevel #0 $l} res]
        puts "$rc $l ==> $res"
    }
}
EOF

printf '11 22 // c\n/* x\n y */ @3 aB\n' > m.hex
printf '11 /* x\n\n' > bad1.hex
printf '@zz 1\n' > bad2.hex
printf '1 2 3 4 5\n' > bad3.hex
printf '1 g\n' > bad4.hex

cat > vhdl.txt <<'EOF'
run foo
run 1
run 1 xs
run -json 5 ns
run 1.25 ns
run -bad
step -bad
step -command
step -json
step -over
step -out
step -time
breakpoint
breakpoint foo
breakpoint add
breakpoint add 1
breakpoint add 1 ns
breakpoint add 5 xs
breakpoint add nosuch.vhd:3
breakpoint add tclcmd1.vhd:x
breakpoint add -hits x tclcmd1.vhd:57
breakpoint add -hits 0 tclcmd1.vhd:57
breakpoint add -condition {v >} tclcmd1.vhd:57
breakpoint add -condition {v > 100} tclcmd1.vhd:57
breakpoint list
breakpoint list -json
breakpoint list -bad
breakpoint delete
breakpoint delete foo
breakpoint delete 99
breakpoint delete all
when -bad
when {/a/i ==} {}
when {/a/nosuch == 1} {}
when {/a/m == 1} {}
when {/a/rc == 1} {}
when {/a/r > 1.0} {stop}
when {/a/s == "hello"} {}
when {/a/gt == 5} {}
when -label foo {/a/i == 1} {stop}
when -label foo {/a/i == 0} {stop}
when
when -json
nowhen
nowhen -bad
nowhen nosuch
nowhen -json foo
nowhen all
stop x
stop
stack
stack -bad
stack x
locals
locals -bad
locals x
locals -frame
locals -frame x
examine
examine -bad /a/i
examine -radix
examine -radix foo /a/i
examine -limit x /a/i
examine -limit 5 /a/big
examine -hex /a/big
examine -bin /a/big
examine -unsigned /a/big
examine -hex /a/rc
examine /a/rc /a/m /a/rr /a/t /a/s /a/c /a/gr /a/gs /a/gt /a/k
examine /a/rr(1)
examine /a/rr(9)
examine /a/m(1,2)
examine /a/m(1)
examine /a/rc.r
examine /a/rc.nosuch
examine /a/p/v /a/p/q
examine /a/g(1)/z
examine -json /a/rc /a/rr
examine -all /a
examine -all -kind foo /a
examine -all -kind signal,port -r /a
force /a/i
force /a/i x
force /a/i '1' 5
force /a/i '1' {5 xs}
force /a/i '1' {5 ns} '0' {3 ns}
force /a/i '1' -repeat {5 ns}
force -repeat {2 ns} /a/i '1' {0 ns} '0' {3 ns}
force -cancel x /a/i '1'
force /a/r 2.25
force /a/r abc
force /a/m 3
force /a/rc 3
force /a/t {3 ns}
force /a/s "world"
force /a/c 'x'
force /a/rr(1) 3.5
force /a/big(3) '1'
force /a/big(3 to 5) "111"
force /a/big(5 downto 3) "111"
force /a/k 3
force /a/l -2147483649
force /a/l 99999999999999999999
force /a/l -2147483648
force /a/t {9e30 ns}
force /a/p/v 3
force /a/l 3000000000
force
force -json
force -bad
noforce
noforce -bad
noforce /a/nosuch
noforce *
deposit
deposit /a/i
deposit -bad /a/i '1'
deposit /a/r 5.5
examine /a/r
deposit -json /a/l 77
readmem
readmem -bad x y
readmem nosuch.hex /a/big
readmem m.hex /a/i
readmem m.hex /a/m
readmem m.hex /a/nosuch
log -bad
log /a/nosuch
log -status
log
log -json
nolog
describe
describe -bad
describe /a/nosuch
describe /a/u/o /a/u/b /a/u/l /a/u/i /a/big /a/rc /a/m /a/rr /a/gr /a/k /a/p/v /a/p/q /a/g(1) /a
describe -json -location /a/big /a/rc
processes
processes -json
processes -bad
processes a b
processes /nosuch/*
coverage
coverage save
coverage foo
coverage save -bad
find
find foo
find signals
find signals -bad *
find signals -r *
find objects -kind foo /a
find objects -limit x /a
find objects -value -limit 4 /a
find regions -r *
find regions /a/g*
restart x
restart
exit x
exit -code
exit -code foo
describe /a/u /u /a /
describe /a/i /a/big /a/m /a/rr /a/gr /a/k /a/p/v /a/p/q
examine /a/m /a/rr /a/t /a/s /a/c /a/gr /a/gs /a/gt /a/k
examine -json /a/rr /a/m
describe -json -location /a/big
find regions /a/u*
find signals /a/r*
find signals /a/u/*
find objects /a/r*
find objects /a/u
examine -all -kind signal /a/u
EOF

cat > verilog.txt <<'EOF'
run 12 ns
describe /b/wa /b/wo /b/t0 /b/t1 /b/ta /b/to /b/s0 /b/s1 /b/t /b/uw /b/tr
describe /b/r /b/sr /b/i /b/tm /b/by /b/s /b/q /b/d /b/as /b/col /b/ps /b/us /b/mem /b/m2 /b/ev /b/wide /b/sg /b/ia /b/ra
describe /b/u/PR /b/u/P /b/u/PS /b/u/LP /b/u/a /b/u/y /b/u/w /b/u /b/blk
describe -json /b/m2 /b/as /b/us
examine /b/wa /b/wo /b/t0 /b/t1 /b/ta /b/to /b/s0 /b/s1 /b/t /b/uw /b/tr
examine /b/r
examine /b/sr
examine /b/i
examine /b/tm
examine /b/by
examine /b/s
examine /b/q
examine /b/d
examine /b/as
examine /b/col
examine /b/ps
examine /b/us
examine /b/mem
examine /b/mem(1)
examine /b/mem\[1\]
examine /b/m2
examine /b/m2(1)
examine /b/m2(1)(2)
examine /b/ev
examine -hex /b/wide
examine /b/ia
examine /b/ra
examine /b/ra(1)
examine /b/u/PR
examine /b/u/P
examine /b/u/PS
examine /b/u/LP
examine -hex /b/u/LP
examine /b/blk/loc
examine -all /b/u
force /b/r 3.5
examine /b/r
force /b/r abc
force /b/sr 2.5
force /b/i -7
force /b/i 'o17
force /b/i 32'O17
force /b/i 8'q1
force /b/a 1'bz
force /b/mem 3
force /b/mem(1) 8'hA5
examine /b/mem(1)
force /b/s "abc"
force /b/q 3
force /b/col 0
examine /b/col
force /b/col GREEN
force /b/ps 5'b10101
force /b/us 5
force /b/ra(1) 9.5
examine /b/ra
deposit /b/tm 99
deposit /b/wide 70'h3fffffffffffffffff
examine -hex /b/wide
force -json
noforce *
readmem m.hex /b/mem
examine /b/mem
readmem m.hex /b/m2
readmem m.hex /b/ia
readmem m.hex /b/mem 5
readmem m.hex /b/mem 3 0
examine /b/mem
readmem m.hex /b/mem x
readmem bad1.hex /b/mem
readmem bad2.hex /b/mem
readmem bad3.hex /b/mem
readmem bad4.hex /b/mem
when {/b/r > 2.0} {}
when {/b/s == "text"} {}
when {/b/q == 1} {}
when {/b/col == GREEN} {}
when {/b/mem(1) == 8'h22} {}
when {/b/us == 1} {}
when {/b/wide == 5} {}
when
find objects -value /b
find objects -value -kind parameter,localparam -r /b
find regions /b/*
describe /b/u/PR /b/u/P /b/u/PS /b/u/LP /b/u/a /b/u/y /b/u/w
find objects -value /b/u
EOF

nvc --std=2008 -a tclcmd1.vhd tclcmd1.sv -e a -e b
COMMANDS=vhdl.txt nvc --do a check.tcl > out1.txt
COMMANDS=verilog.txt nvc --do b check.tcl > out2.txt

cat out1.txt out2.txt | tr -d '\r' > out.txt
diff -u $R/gold/tclcmd1.txt out.txt

# Help for all commands
cat > help.tcl <<'EOF'
help
foreach c {run find examine force coverage} { help $c }
puts [catch {help foo} msg]
puts $msg
puts [catch {help a b} msg]
puts $msg
copyright
EOF
nvc --do a help.tcl > help.txt
grep "List of supported commands" help.txt
grep "describe  *Return information about an object or region" help.txt
grep "find regions -r" help.txt
grep "coverage save snapshot.ncdb" help.txt
grep "invalid command 'foo'" help.txt
grep "Nick Gasson" help.txt
