set -xe

# The default binding of a component in library MYLIB finds the entity in
# library WORK (searched like any other library) and its architecture there
nvc --work=mylib -a $TESTDIR/regress/bind_lib1_wrap.vhd
nvc -L . -a $TESTDIR/regress/bind_lib1.vhd -e bind_lib1 -r 2>&1 | tee out

grep -q PASSED out
! grep -q "no suitable architecture" out
