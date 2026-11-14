set -xe

nvc -a $TESTDIR/regress/live1.v $TESTDIR/regress/live1.vhd -e live1 \
    --do --format=live --wave=live1.lvw $TESTDIR/regress/live1.tcl
