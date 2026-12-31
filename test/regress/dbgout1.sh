set -e

# The output of the switches for debugging the simulator. Its text changes with
# every change of the code generator, so what is checked is that it is there,
# and that the simulation prints the same as without the switches.

pwd
which nvc

R=$TESTDIR/regress
export R

cat > one.sh <<'EOF'
# one.sh FILE...: analyse, elaborate and run without and with the switches

sim() {
  nvc --std=2008 -a --psl --relaxed $R/$f -e --no-save --jit -V $top \
    -r --stop-time=1us --exit-severity=failure 2>&1 </dev/null || true
}

for f in "$@"; do
  top=${f%.*}
  mkdir -p $top
  (
    cd $top
    sim | grep -aE '^\*\* (Note|Error|Fatal|Failure): [0-9]+' >plain.txt || true

    export NVC_LOWER_VERBOSE=1 NVC_JIT_VERBOSE=1 NVC_PSL_VERBOSE=1 \
           NVC_ASM_VERBOSE=1 NVC_EVAL_VERBOSE=1 NVC_ELAB_VERBOSE=1 \
           NVC_LLVM_VERBOSE=1 NVC_GVN_VERBOSE=1 NVC_DCE_VERBOSE=1 \
           NVC_CFG_VERBOSE=1 NVC_RA_VERBOSE=1 NVC_LAYOUT_VERBOSE=1 \
           NVC_JIT_THRESHOLD=1 NVC_JIT_ASYNC=0
    sim >all.txt
    grep -aE '^\*\* (Note|Error|Fatal|Failure): [0-9]+' all.txt >debug.txt || true
    cmp plain.txt debug.txt >cmp.txt 2>&1 \
      && grep -a -q '^Name  ' all.txt \
      && grep -a -q '^Begin' all.txt \
      && ! grep -a -q 'Caught signal\|Assertion .* failed' all.txt \
      && echo ok >ok || true
    tail -5 all.txt >end.txt
    rm all.txt
  )
done
EOF

cat > files.txt <<'EOF'
agg16.vhd
alias15.vhd
array1.vhd
assert3.vhd
attr17.vhd
block1.vhd
case1.vhd
class1.sv
class8.sv
conv1.vhd
dynarr1.sv
driver1.vhd
elab1.vhd
enummeth1.sv
file1.vhd
force1.vhd
gate1.v
genpack1.vhd
gentype1.vhd
group1.vhd
guard1.vhd
ieee1.vhd
implicit1.vhd
inside1.sv
instarr1.sv
issue858.vhd
logical1.vhd
param1.v
pattern9.sv
predef1.vhd
proc1.vhd
psl1.vhd
psl5.vhd
queue9.sv
real1.vhd
record1.vhd
shared1.vhd
signal15.vhd
slice1.vhd
stream1.sv
struct1.sv
sva1.sv
sva5.sv
svops1.sv
switch3.sv
synopsys1.vhd
timing1.v
udp1.v
union1.sv
value1.vhd
vcase1.sv
vfunc1.sv
vital1.vhd
vlparray1.sv
vstr1.sv
wait1.vhd
wide8.sv
EOF

sed 's/\r//' files.txt | xargs -n 4 -P 8 sh one.sh

rc=0
while read f; do
  if [ ! -f ${f%.*}/ok ]; then
    echo "$f failed"
    cat ${f%.*}/cmp.txt ${f%.*}/end.txt
    rc=1
  fi
done < files.txt
exit $rc
