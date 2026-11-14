set -xe

nvc -a $TESTDIR/regress/sdf1.vhd

# Default values of the timing generics without an SDF file
nvc -e sdf1 -r > none.txt 2>&1
grep PASSED none.txt
test $(grep -c VIOLATION none.txt) = 0

# Minimum, typical and maximum values, the region named in two ways
nvc -e --sdf=min=dut=$TESTDIR/regress/sdf1.sdf -gmode=min sdf1 -r \
    > min.txt 2>&1
nvc -e --sdf=$TESTDIR/regress/sdf1.sdf -gmode=typ sdf1 -r 2> typ0.txt || true
nvc -e --sdf=typ=/sdf1/dut=$TESTDIR/regress/sdf1.sdf -gmode=typ sdf1 -r \
    > typ.txt 2>&1
nvc -e --sdf=max=dut=$TESTDIR/regress/sdf1.sdf -gmode=max sdf1 -r \
    > max.txt 2>&1

grep PASSED min.txt typ.txt max.txt

# Setup violation with the typical and maximum limits only, width and
# period violations with all three
test $(grep -c "SETUP High VIOLATION" min.txt) = 0
test $(grep -c "SETUP High VIOLATION" typ.txt) = 1
test $(grep -c "SETUP High VIOLATION" max.txt) = 1
test $(grep -c "PULSE WIDTH High VIOLATION" max.txt) = 1
test $(grep -c "PERIOD High VIOLATION" max.txt) = 1

# Instances of the SDF file outside the region are reported
grep "SDF: instance r1 was not found" typ0.txt
