set -xe

# The name of a subroutine in another instance is not a value

nvc -a $TESTDIR/regress/fname1.sv
! nvc -e fname1 2>err
cat err

test $(grep -c "Error:" err) -eq 6
test $(grep -c "function 'f' must be called with parentheses" err) -eq 4
grep "task 'tk' does not have a value" err
grep "void function 'vf' does not have a value" err
! grep "Caught\|Fatal" err
