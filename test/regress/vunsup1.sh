set -xe

# These crashed instead of printing an error

nvc -a $TESTDIR/regress/vunsup1.sv

if nvc -e --no-save vunsup1a -r >out1 2>&1; then
  exit 1
fi

cat out1
grep "sorry, unpacked struct types are not supported" out1

if nvc -e --no-save vunsup1b -r >out2 2>&1; then
  exit 1
fi

cat out2
grep "sorry, selecting an element of a dynamic array is not supported" out2
