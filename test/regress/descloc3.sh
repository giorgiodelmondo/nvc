set -xe

nvc -a $TESTDIR/regress/descloc3.v $TESTDIR/regress/descloc3.vhd \
    -e descloc3 --do $TESTDIR/regress/descloc3.tcl > out.txt

grep PASSED out.txt
