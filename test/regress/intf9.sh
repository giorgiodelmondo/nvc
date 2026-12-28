set -xe

# The files of a design can be analysed again when an interface is declared
# after the modules which use it

pwd
which nvc

cat >late1.sv <<EOF
module sub(late b, output logic [7:0] o);
  assign o = b.d + 1;
endmodule
interface late; logic [7:0] d = 4; endinterface
module top; late l(); wire [7:0] o; sub s(l, o);
  initial #1 if (o == 5) \$display("PASSED");
endmodule
EOF

head -3 late1.sv >late2.sv
tail -n +4 late1.sv >late3.sv

for i in 1 2 3; do
  nvc --work=one -a late1.sv -e top -r top | grep PASSED
  nvc --work=two -a late2.sv late3.sv -e top -r top | grep PASSED
done
