set -xe

cp $TESTDIR/regress/vsdf3.sdf .

nvc -a $TESTDIR/regress/vsdf3.v -e --no-save vsdf3 -r | tee out.txt
grep PASSED out.txt

# The elaborated design is saved and run later
nvc -e -j vsdf3 -r > jit.txt 2>&1 || true
grep PASSED jit.txt
nvc -e vsdf3
nvc -r vsdf3 > later.txt 2>&1 || true
grep PASSED later.txt
