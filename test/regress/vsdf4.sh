set -xe

cp $TESTDIR/regress/vsdf4.sdf .

nvc -a $TESTDIR/regress/vsdf4.v

nvc -e vsdf4 -r > typ.txt 2>&1
grep "y1 1 102" typ.txt
grep "delay 102" typ.txt
grep "P 20 22 6" typ.txt

nvc -e --delays=min vsdf4 -r > min.txt 2>&1
grep "y1 1 101" min.txt
grep "delay 101" min.txt
grep "P 10 11 5" min.txt

nvc -e --delays=max vsdf4 -r > max.txt 2>&1
grep "y1 1 103" max.txt
grep "delay 103" max.txt
grep "P 30 33 7" max.txt

! nvc -e --delays=other vsdf4 > err.txt 2>&1
grep "invalid argument 'other' for --delays option" err.txt

# The option is also used for the values of the SDF file.  The contents of
# the cell with the wrong instance name are ignored.
nvc -a -DCALL $TESTDIR/regress/vsdf4.v
nvc -e --delays=max vsdf4
nvc -r vsdf4 > sdf.txt 2>&1 || true
grep "y1 1 113" sdf.txt
grep "y2 1 123" sdf.txt
grep "y3 1 103" sdf.txt
grep "path from a to nosuch does not match a module path of instance" sdf.txt

# A value which is not in the file does not change the delay
nvc -e vsdf4 -r > sdftyp.txt 2>&1 || true
grep "y1 1 112" sdftyp.txt
grep "y2 1 102" sdftyp.txt
