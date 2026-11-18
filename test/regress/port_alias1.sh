set -xe

# Collapsed Verilog ports are visible in the instance: shell and wave dump
nvc -a $TESTDIR/regress/port_alias1.v -e port_alias1 \
    --do $TESTDIR/regress/port_alias1.tcl > out
grep -q PASSED out

nvc -r port_alias1 --wave=w.vcd --format=vcd --stop-time=1ns
awk '/\$scope module u \$end/,/\$upscope/' w.vcd > scope_u
grep -q ' i \$end' scope_u
grep -q ' o \$end' scope_u
grep -q ' v\[3:0\] \$end' scope_u
