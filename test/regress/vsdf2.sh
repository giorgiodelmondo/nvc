set -xe

R=$TESTDIR/regress

nvc -a $R/vsdf2.v

# No violations with the limits of the source
nvc -e vsdf2 -r > none.txt 2>&1
grep "before 0000" none.txt
grep "after 000" none.txt
grep "clock 0000" none.txt

nvc -e --sdf=$R/vsdf2.sdf vsdf2 -r > out.txt 2>&1 || true
grep "before 1111" out.txt
grep "after 111" out.txt
grep "clock 1011" out.txt
grep "\$width(315ps, 410ps, 99ps)" out.txt
grep "\$period(110ps, 315ps, 300ps)" out.txt
grep "\$skew(110ps, 215ps, 50ps)" out.txt

# One warning for each entry which cannot be used
grep "timing check d negedge clk does not match" out.txt
grep "timing check nosuch posedge clk does not match" out.txt
grep "timing check d does not match" out.txt
grep "d posedge clk does not match a timing check with this condition" out.txt
test $(grep -c "Warning:.*does not match" out.txt) = 4
