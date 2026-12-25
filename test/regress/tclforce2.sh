set -xe

nvc -a $TESTDIR/regress/tclforce2.v -e tclforce2 \
    --do $TESTDIR/regress/tclforce2.tcl > out.txt

grep "finish at" out.txt
grep PASSED out.txt
