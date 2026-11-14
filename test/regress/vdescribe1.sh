set -xe

nvc -a $TESTDIR/regress/vdescribe1.v -e vdescribe1 \
    --do $TESTDIR/regress/vdescribe1.tcl > out.txt

grep PASSED out.txt
