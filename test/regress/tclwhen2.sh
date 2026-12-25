set -xe

nvc --std=1993 -a $TESTDIR/regress/tclwhen1.vhd -e tclwhen1 \
    --do $TESTDIR/regress/tclwhen2.tcl 2>err.txt

grep "Error: .*oops" err.txt
grep "Note: .*the script of condition 10 failed" err.txt
