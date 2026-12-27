set -xe

cat >wave16.sv <<EOF
module wave16;
  string s;
  initial #5 \$display("done");
endmodule
EOF

nvc --std=2008 -a wave16.sv -e wave16 -r wave16 --format=vcd --wave=wave16.vcd
cat wave16.vcd
grep 'enddefinitions' wave16.vcd
grep '#5' wave16.vcd
