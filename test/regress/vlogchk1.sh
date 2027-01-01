set -e

# Verilog source which is not valid

check () {
  ! nvc -a $1.sv -e $1 -r $1 >$1.log 2>&1
  cat $1.log
  grep -F "$2" $1.log
  # There must be a message and not an internal error
  ! grep -E "Registers|Caught" $1.log
}

cat >uwire2.sv <<'EOF'
module uwire2;
   uwire [3:0] c;
   assign c[2:0] = 1;
   assign c[3:2] = 1;                       // Error
endmodule
EOF

check uwire2 "net 'c' is driven by a continuous assignment"
