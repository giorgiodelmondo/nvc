set -xe

pwd
which nvc

nvc -a $TESTDIR/regress/idle1.v -e idle1 -r | tee run.log
grep PASSED run.log

nvc -r --no-idle-skip idle1 > off.log
cmp run.log off.log

# Run the idle processes and verify that they have no effect
export NVC_IDLE_SKIP=2
nvc -r idle1 > check.log
cmp run.log check.log
