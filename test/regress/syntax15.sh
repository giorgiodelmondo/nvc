set -e

# Messages for Verilog source which is not supported or not valid

cat >portdims.sv <<'EOF'
module portdims(a, b);
   input [3:0] a;
   output [3:0] b [0:1];
   reg [3:0] b;                             // Error
endmodule
EOF

for t in portdims; do
   ! nvc --messages=compact -a $t.sv 2>$t.txt
   echo "$t"
   sed -e '/^debug:/d' -e 's/^[^ ]*[.]sv:/:/' $t.txt
done >out.txt

diff -u $TESTDIR/regress/gold/syntax15.txt out.txt
