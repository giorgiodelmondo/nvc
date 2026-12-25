set -xe

nvc -a $TESTDIR/regress/tclwhen3.sv -e tclwhen3 \
    --do $TESTDIR/regress/tclwhen3.tcl
