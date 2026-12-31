set -xe

pwd
which nvc

# Trace of the calls and errors of a VHPI program

export TEST_NAME=vhpi39

nvc --std=2008 -a $TESTDIR/regress/vhpi39.vhd -e vhpi39 \
    -r --load=vhpi_test --vhpi-trace --vhpi-debug vhpi39 >out 2>&1 || { tail -40 out; exit 1; }

grep "all checks done" out
grep -m1 "VHPI: vhpi_get property=vhpiKindP handle=.*INVALID" out
grep "VHPI: vhpi_register_cb .*reason=vhpiCbStartOfSimulation" out
grep -m1 "vhpiSigDeclK Name=S" out
grep -m1 "vhpiIntRangeK .*LeftBound=1 RightBound=5" out
grep -m1 "Reason=vhpiCbEndOfSimulation State=vhpiEnable" out
grep "Error: .*suffix nothere not found in prefix" out

# And of the system tasks and functions of a Verilog program

unset TEST_NAME

cat >plitrace1.v <<EOF
module plitrace1;
  reg [7:0] r = 5;
  initial begin
    \$display("r is %d", r + 1);
    \$display;
  end
endmodule
EOF

nvc -a plitrace1.v -e plitrace1 -r --vhpi-trace plitrace1 >out 2>&1

grep "r is          6" out
grep "VPI: vpi_iterate type=vpiArgument" out
grep "VPI: vpi_get_value handle=.*vpiOperation OpType=24" out
