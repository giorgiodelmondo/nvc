set -xe

nvc -a $TESTDIR/regress/wide8.sv -e wide8 -r | tee run.log
grep PASSED run.log
grep big run.log > big.log

# The result does not depend on the place of the intermediate results
NVC_STACK_VECTORS=0 nvc -e --no-save wide8 -r > heap.log
grep big heap.log | diff big.log -

# The interpreter and the compiled code
NVC_JIT_THRESHOLD=0 nvc -e --no-save wide8 -r > interp.log
grep big interp.log | diff big.log -
NVC_JIT_THRESHOLD=1 nvc -e --no-save wide8 -r > compiled.log
grep big compiled.log | diff big.log -
