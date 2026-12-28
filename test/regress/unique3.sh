set -xe

pwd
which nvc

nvc -a $TESTDIR/regress/unique2.sv -e unique2 -r > out 2>&1
[ $(grep -c "branch of the" out) = 12 ]

# The option is stored with the elaborated design
nvc -e --no-unique-checks unique2
nvc -r unique2 > out 2>&1
grep "done" out
! grep "branch of the" out
