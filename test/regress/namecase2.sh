set -e

# Units which differ only in case, analysed by several commands

mkdir -p src
echo 'module top; initial $display("first top"); endmodule' >src/a.v
echo 'module Top; top u(); initial #1 $display("second Top"); endmodule' \
    >src/b.v

run () {
  nvc -e $1 -r $1 >out.txt 2>&1
  cat out.txt
}

nvc -a src/a.v
nvc -a src/b.v

run top
grep "first top" out.txt
if grep "second" out.txt; then exit 1; fi
run Top
grep "first top" out.txt
grep "second Top" out.txt

# In separate commands and again in the other order
nvc -e --jit --no-save Top -r Top | grep "second Top"
nvc -a src/b.v
nvc -a src/a.v
run Top
grep "first top" out.txt
grep "second Top" out.txt

# The name can still be written in another case if there is only one unit
echo 'module Single; initial $display("single"); endmodule' >src/c.v
nvc -a src/c.v
run single
grep "single" out.txt

# A module which gets another name in the same file replaces the old one and
# is the one which VHDL finds
echo 'module SINGLE; initial $display("renamed"); endmodule' >src/c.v
cat >src/d.vhd <<'EOT'
entity wrap is end entity;
architecture test of wrap is
    component single is end component;
begin
    u : component single;
end architecture;
EOT
touch -t 203001010000 src/c.v
nvc -a src/c.v -a src/d.vhd >out.txt 2>&1
cat out.txt
if grep "Warning" out.txt; then exit 1; fi
run wrap
grep "renamed" out.txt
