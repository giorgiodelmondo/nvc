set -xe

nvc -a $TESTDIR/regress/sdf3.vhd

# The architecture named in the configuration is used with and without an
# SDF file
nvc -e sdf3 -r > none.txt 2>&1
grep "value 1 at 11000000 fs" none.txt

nvc -e --sdf=$TESTDIR/regress/sdf3.sdf sdf3 -r > sdf.txt 2>&1
grep "value 1 at 13000000 fs" sdf.txt
