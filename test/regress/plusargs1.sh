set -xe

nvc -a $TESTDIR/regress/plusargs1.v -e plusargs1

# After the run command
nvc -r plusargs1 +VERBOSE +N=42 +N=43 +NEG=-7 +H=1234_5678_9abc_def0_1234x \
    +O=17 +B=1x01 +R=2.75 +S=hi.txt +EMPTY= +BAD=1q +CHECK > out.txt 2> err.txt
cat out.txt err.txt
cat > expect.txt <<EOF
verbose
42
-7
0000123456789abcdef01234x
4x
00000000017
00001x01
2.750000
3
[hi.txt] [    hi.txt]
e 0
e []
bad xxxxxxxx
var
i=0
PASSED
EOF
tr -d '\r' < out.txt | diff -u expect.txt -
grep 'invalid value 1q for $value$plusargs' err.txt
! grep "no VHPI plugin" err.txt

# Before the first command
nvc +N=11 -r plusargs1 +VERB > out.txt
grep verbose out.txt
grep "^11" out.txt

nvc -r plusargs1 > out.txt
! grep verbose out.txt
grep "^i=5" out.txt
