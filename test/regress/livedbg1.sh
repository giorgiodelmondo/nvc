set -xe

nvc -a $TESTDIR/regress/tcldbg3.vhd -e tcldbg3 \
    --do --format=live --wave=livedbg1.lvw $TESTDIR/regress/livedbg1.tcl
