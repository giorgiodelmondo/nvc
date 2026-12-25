set -xe

nvc -a $TESTDIR/regress/tclforce3.vhd
nvc -e tclforce3 \
    --do --format=vcd --wave=out.vcd $TESTDIR/regress/tclforce3.tcl > out.txt

diff -u - out.txt <<EOT
end 143000000
force /clk '1', '0' at 145 ns, '0' at 152 ns, '1' at 153 ns, repeat 10 ns
force /quiet '1'
EOT

# Times and values of the forced signals
sed -n -e '1,/enddefinitions/d' -e '/^#/p' -e '/^[01]/p' out.vcd \
    | head -n 20 > edges.txt

diff -u - edges.txt <<EOT
#0
0"
0!
#13000000
1!
#15000000
0!
#16000000
1"
#23000000
1!
#25000000
0!
#33000000
1!
#35000000
0!
#43000000
1!
#45000000
EOT

# Time never goes back in the live stream
nvc -e tclforce3 \
    --do --format=live --wave=out.lvw $TESTDIR/regress/tclforce3.tcl
sed -n -e 's/^#//p' out.lvw > times.txt
sort -n -c times.txt
grep -x 13000000 times.txt
