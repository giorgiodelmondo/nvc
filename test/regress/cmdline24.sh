set -xe

R=$TESTDIR/regress

# These do not change the library
nvc --std=2008 --syntax $R/signal1.vhd $R/class1.sv $R/sva5.sv
test ! -e work/WORK.SIGNAL1
echo 'module m; initial x = ; endmodule' > bad.v
if nvc --syntax bad.v 2> err.txt; then
    exit 1
fi
grep "unexpected ; while parsing" err.txt

# Messages on a single line
if nvc --messages=compact -a bad.v 2> err.txt; then
    exit 1
fi
grep "^bad.v:1:23: error: unexpected ;" err.txt
if nvc --messages=other -a bad.v 2> err.txt; then
    exit 1
fi
grep "invalid message style 'other'" err.txt

nvc -a $R/signal1.vhd -e signal1
nvc --list > list.txt
grep "SIGNAL1-TEST *: Architecture" list.txt
nvc --make signal1 > make.txt
grep "nvc -e signal1" make.txt
nvc --make --deps-only signal1 > make.txt
if grep "nvc -e" make.txt; then
    exit 1
fi
nvc --help > help.txt
grep -e "--dump" help.txt

if nvc --install nosuch 2> err.txt; then
    exit 1
fi
grep "nosuch" err.txt
