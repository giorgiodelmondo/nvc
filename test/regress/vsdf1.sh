set -xe

nvc -a $TESTDIR/regress/vsdf1.v

# Limits of the source without an SDF file
nvc -e vsdf1 -r > none.txt 2>&1
test $(grep -c "timing check violation" none.txt) = 0

# Only the instance r1 is annotated: setup violation with the minimum
# limits, setup and hold violations with the maximum limits
nvc -e --sdf=min=dut=$TESTDIR/regress/vsdf1.sdf vsdf1 -r > min.txt 2>&1 \
    || true
nvc -e --sdf=max=/vsdf1/dut=$TESTDIR/regress/vsdf1.sdf vsdf1 -r > max.txt 2>&1 \
    || true

grep "timing check violation: \$setup(10ns, 11ns, 1500ps)" min.txt
test $(grep -c "timing check violation" min.txt) = 1
grep "timing check violation: \$setup(10ns, 11ns, 2500ps)" max.txt
grep "timing check violation: \$hold(20ns, 20500ps, 800ps)" max.txt
test $(grep -c "timing check violation" max.txt) = 2
test $(grep -c "instance ':vsdf1:dut:r1'" max.txt) = 2

# Module path delays are not annotated yet
grep "SDF: 1 delay of Verilog instance DUT.R1 not annotated" max.txt
