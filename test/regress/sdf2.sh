set -xe

R=$TESTDIR/regress

nvc -a $R/sdf2.vhd
nvc -e --sdf=$R/sdf2.sdf sdf2 -r > out.txt 2>&1
grep "cell checked" out.txt
if grep "Assertion violation" out.txt; then
    exit 1
fi

# One warning for each entry which cannot be used
grep "PORT or INTERCONNECT does not match a generic of U (expected TIPD_NOSUCH)" \
     out.txt
grep "bit-select PORT a of U is not supported" out.txt
grep "cannot annotate generic TPD_ODD_Y of U with type BOOLEAN" out.txt
grep "IOPATH does not match a generic of U (expected TPD_NOSUCH_Y)" out.txt
grep "conditional or bit-select IOPATH a y of U is not supported" out.txt
grep "INCREMENT delays are not supported, ignored for generic TPD_A_Y" out.txt
grep "does not match a generic of U (expected THOLD_D_CLK)" out.txt
grep "does not match a generic of U (expected TPW_D)" out.txt
test $(grep -c "Warning:.*SDF:" out.txt) = 8
