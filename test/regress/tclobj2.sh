set -xe

nvc -a $TESTDIR/regress/tclobj2.sv -e tclobj2 \
    --do $TESTDIR/regress/tclobj2.tcl
