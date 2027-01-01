set -xe

# Errors found during analysis or elaboration

check () {
  ! nvc --std=$1 -a $TESTDIR/regress/$2.vhd -e $2 2>$2.log
  cat $2.log
  while read -r line; do
    grep -F "$line" $2.log
  done < $TESTDIR/regress/gold/$2.txt
  # There must be a message and not an internal error
  ! grep -E "Registers|Caught" $2.log
}

check 1993 partport2
check 1993 idxcons2
check 1993 wrongname1
check 2019 view5chk
check 1993 latearch2
