set -xe

nvc -a $TESTDIR/regress/descloc2.v -e descloc2 \
    --do $TESTDIR/regress/descloc2.tcl > out.txt

grep PASSED out.txt
