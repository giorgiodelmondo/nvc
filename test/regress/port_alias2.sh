set -xe

# Verilog ports connected to a part of a vector are visible in the
# instance: shell and waveform

nvc -a $TESTDIR/regress/port_alias2.v -e port_alias2

cat > cmds.tcl <<'END'
proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        error "$script returned '$actual' (expected '$expected')"
    }
}

run 1 fs
expect {examine /u/o}    0010
expect {examine /u/lf/p} 0101
expect {examine /u/lf/b} 1
expect {examine /u/lf/w} 11010111
expect {examine /u/lf/n} 11
expect {examine /k/p}    1101
expect {examine /k/b}    1
expect {examine /k/w}    11010111
expect {examine /k/n}    10

force /u/lf/p 1111
run 1 fs
expect {examine /u/lf/p} 1111
expect {examine /u/v}    11111110
expect {examine /a}      11010110
noforce /u/lf/p
run 1 fs
expect {examine /u/lf/p} 0100
puts PASSED
END
nvc -e port_alias2 --do cmds.tcl > out
grep PASSED out

nvc -r port_alias2 --wave=w.vcd --format=vcd
tr -d '\r' < w.vcd > w2.vcd
code() {
   awk -v s="$1" -v n="$2" '$1 == "$scope" { scope = $3 }
      $1 == "$var" && scope == s && $5 == n { print $4 }' w2.vcd
}

# Values at time one
sed -n '/^#1$/,/^#2$/p' w2.vcd > at1
grep -F "b0010 $(code u 'o[3:0]')" at1
grep -F "b0101 $(code lf 'p[3:0]')" at1
grep -F "1$(code lf b)" at1
grep -F "b11 $(code lf 'n[1:0]')" at1
grep -F "b1101 $(code k 'p[3:0]')" at1
grep -F "1$(code k b)" at1
grep -F "b10 $(code k 'n[1:0]')" at1

# Shares the variable of the whole vector
[ "$(code lf 'w[7:0]')" = "$(code u 'v[7:0]')" ]
