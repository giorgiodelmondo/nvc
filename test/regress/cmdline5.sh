set -xe

pwd
which nvc

nvc --std=1993 -a $TESTDIR/regress/ieee1.vhd

nvc --std=1993 --print-deps IEEE1 IEEE1-TEST > deps

# The order depends on the names of the source and build directories
grep "WORK.IEEE1-TEST: " deps > line
grep -E "[ /]test/regress/ieee1.vhd( |$)" line
grep -E "std/STD.STANDARD( |$)" line
grep -E "ieee/IEEE.STD_LOGIC_1164( |$)" line
