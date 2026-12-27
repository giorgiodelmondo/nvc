set -xe

nvc -a $TESTDIR/regress/threads1.sv -e threads1

# The name of a worker thread with two digits did not fit in its buffer
for n in 1 2 11 16 64; do
  NVC_MAX_THREADS=$n nvc -r threads1 | tee out
  grep PASS out
done
