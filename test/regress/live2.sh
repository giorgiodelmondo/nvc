set -xe

nvc -a $TESTDIR/regress/live2.vhd -e live2 \
    --do --format=live --wave=live2.lvw $TESTDIR/regress/live2.tcl
