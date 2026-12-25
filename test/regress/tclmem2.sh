set -xe

nvc -a $TESTDIR/regress/tclmem2.v -e tclmem2 --do $TESTDIR/regress/tclmem2.tcl \
    > out.txt

diff -u - out.txt <<EOF
a5 11 XX 3c
EOF
