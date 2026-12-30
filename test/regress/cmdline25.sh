set -e

# Exit code and first message for each of these command lines

R=$TESTDIR/regress
export HOME=$PWD

: > empty.tcl
printf '$NOSUCHVAR/x.vhd\n' > env.f
nvc -a $R/signal1.vhd -e --cover signal1 -r

while read -r line; do
    set -f
    rc=0
    nvc $(echo "$line" | sed "s#\$R#$R#g") < /dev/null > msg.txt 2>&1 || rc=$?
    set +f
    printf '%s | %s | ' "$line" $rc
    grep -v 'Debug:' msg.txt | sed "s#$R#R#g;1q" | tr -d '\r' | cut -c1-120 \
        | grep . || echo
done > out.txt <<'EOF'
-a
-a --nosuch x.vhd
-a --error-limit
-a --error-limit=abc x.vhd
-a --check-synthesis $R/signal1.vhd
-a --keywords=1800-2009 $R/signal1.vhd
-a --keywords=foo x.v
-a --files=nosuch.f
-a nosuch.vhd
-a $R/sdf2.sdf
-a -f env.f
-e
-e --nosuch signal1
-e -g
-e -gfoo signal1
-e -O9 signal1
-e nosuch
-e signal1 extra
-e --cover=nosuch signal1
-e --cover=statement,threshold-2,ignore-arrays-from-8,exclude-unreachable signal1
-e --sdf=nosuch.sdf signal1
-e --sdf=$R/signal1.vhd signal1
-r
-r nosuch
-r signal1 --stop-time=abc
-r signal1 --stop-time=10xs
-r signal1 --stop-time=1ms
-r signal1 --stop-time=1sec
-r signal1 --ieee-warnings=maybe
-r signal1 --ieee-warnings=off
-r signal1 --exit-severity=bad
-r signal1 --profile
-r signal1 --format=xyz
-r signal1 --gtkw
-r signal1 --nosuch
-r signal1 --load=nosuch.so
-r signal1 --wave=a.fst --gtkw=a.gtkw --dump-arrays
-r signal1 +plus=1
-H 1k -r signal1
-H abc -r signal1
-H 0 -r signal1
-M 16m -r signal1
--print-deps --nosuch
--print-deps nosuch
--make --nosuch
--make nosuch
--list --nosuch
--init --nosuch
--install --nosuch
--syntax --nosuch
--do
--do --nosuch x.tcl
--do nosuch.tcl
--do signal1 nosuch.tcl
--do nosuch2 empty.tcl
--do --wave=b.fst --format=xyz signal1 empty.tcl
--do --wave --gtkw signal1 empty.tcl
--do --wave=b.fst --gtkw --include=*x* --exclude=*y* signal1 empty.tcl
--do --gtkw signal1 empty.tcl
--do --wave empty.tcl
-i --nosuch
--cover-export
--cover-export --format=foo signal1.ncdb
--cover-export signal1.ncdb
--cover-export --format=xml nosuch.covdb
--cover-export --format=xml -o x.xml signal1
--cover-export --nosuch
--cover-report
--cover-report -o rep nosuch.covdb
--cover-report signal1.ncdb
--cover-report --nosuch
--cover-report -o rep --dont-print=foo signal1.ncdb
--cover-report -o rep --dont-print=covered,uncovered --item-limit=3 signal1.ncdb
--cover-merge
--cover-merge signal1.ncdb
--cover-merge --nosuch
--cover-merge --merge-mode=foo -o m.covdb signal1.ncdb signal1.ncdb
--cover-merge --merge-mode=intersect -o m.covdb signal1.ncdb signal1.ncdb
--cover-merge --merge-mode=union -o m2.covdb signal1.ncdb signal1.ncdb
--preprocess
--preprocess --nosuch x.v
--preprocess -I inc nosuch.v
--std=1987 -a x.vhd
--std=2003 -a x.vhd
--std=abc -a x.vhd
--map=foo -a x.vhd
--map=work:foo -a x.vhd
--nosuch
--ignore-time -r signal1
--force-init -r signal1
--stderr=bad -r signal1
--stderr=error -r signal1
--messages=full -r signal1
--dump nosuch
--dump --nosuch
--dump -a signal1
--dump -e signal1
--aotgen nosuch
-e --cover=all,threshold-2,ignore-arrays-from-8 signal1
--dump -b signal1
--cover-report -o rep2 --dont-print=covered,uncovered,excluded --item-limit=3 signal1.ncdb
--cover-export --format=json -o x.json signal1.ncdb
--cover-export --format=cobertura -o x.xml signal1.ncdb
EOF

diff -u $R/gold/cmdline25.txt out.txt

grep "<coverage" x.xml
test -s x.json
test -s a.fst
test -s b.fst
test -s signal1.fst
