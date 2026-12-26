set -e

nvc -a $TESTDIR/regress/tclexit1.sv -e bad -e good -e last

check () {
  # check TOP SCRIPT STATUS
  echo "$2" > script.tcl
  status=0
  nvc --do $1 script.tcl > out.txt 2>&1 || status=$?
  if [ $status -ne $3 ]; then
    cat out.txt
    echo "$1: '$2' gave status $status instead of $3"
    exit 1
  fi
}

check bad "run; exit" 1
check bad "run" 1
check bad "run; exit -code 0" 0
check bad "run; exit -code 4" 4
check bad "exit" 0
check bad "run; restart; exit" 0
check good "run; exit" 0
check good "run" 0
check good "run; exit -code 2" 2
check last "run; exit" 1

echo "run" | nvc -i bad && exit 1
echo "run" | nvc -i good
