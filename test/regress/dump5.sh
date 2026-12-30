set -e

# Print every unit of a number of designs with many kinds of statements
R=$TESTDIR/regress
n=0

dump_all () {
    lib=$1
    for u in $(ls $lib | sed -n "s/^$(echo $lib | tr a-z A-Z)\.//p" | grep -v "[$]"); do
        body=
        case $u in
            *-body) body=-b; u=${u%-body} ;;
        esac
        if ! nvc --std=$std --work=$lib --dump $body $u > dump.txt 2> err.txt; then
            echo "cannot dump $u"
            cat err.txt
            exit 1
        fi
        test -s dump.txt
        n=$((n + 1))
    done
}

std=2008
i=0
for f in vstr1 sva1 sva5 class10 vpkg3 wide8 nested1 dpi2 dpi3 ustruct2 \
         wave15 specify8 instarr1 switch3 putdrv1 assoc3 cast5 class8 \
         uarray1 always12 unique1 class9 queue9 typar6 intf2 constw1 concat11 pattern9; do
    i=$((i + 1))
    nvc --std=$std --work=v$i -a --relaxed $R/$f.sv > /dev/null 2>&1
    dump_all v$i
done
for f in vkeyword1 specparam1 ivtest20 ivtest63 case16 udp5 vdefparam1 nettype2 \
         modname1 tclpath2; do
    i=$((i + 1))
    nvc --std=$std --work=v$i -a --relaxed $R/$f.v > /dev/null 2>&1
    dump_all v$i
done
for f in alias15 protected11 protected21 group1 guard4 issue858 signal15 \
         view4; do
    i=$((i + 1))
    std=2019
    nvc --std=$std --work=v$i -a --relaxed $R/$f.vhd > /dev/null 2>&1
    dump_all v$i
done
std=1993
for f in issue829 conf1 psl1; do
    i=$((i + 1))
    nvc --std=$std --work=v$i -a --relaxed --psl $R/$f.vhd > /dev/null 2>&1
    dump_all v$i
done

# The result of the elaboration
nvc --std=2008 --work=e1 -a $R/alias1.vhd -e alias1
nvc --std=2008 --work=e1 --dump -E alias1 > dump.txt
grep "architecture elab" dump.txt

test $n -gt 60
echo "$n units"
