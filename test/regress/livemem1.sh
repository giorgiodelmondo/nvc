set -xe

nvc -a $TESTDIR/regress/wavemem1.vhd -e wavemem1 \
    --do --dump-arrays --format=live --wave=livemem1.lvw \
    $TESTDIR/regress/livemem1.tcl
