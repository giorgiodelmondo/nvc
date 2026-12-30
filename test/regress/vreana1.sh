set -xe

cat > pack.sv <<EOF
package vreana1_pack;
  typedef enum logic { OFF, ON } mode_t;
  parameter int WIDTH = 3;
endpackage
EOF

cat > top.sv <<EOF
module vreana1;
  import vreana1_pack::*;
  logic [WIDTH-1:0] a = '1;
  logic y;
  vreana1_sub #(.MODE(ON)) u (.*);
  initial #1 \$display("%b %0d", y, u.count);
endmodule
EOF

cat > sub.sv <<EOF
module vreana1_sub import vreana1_pack::*;
  #(parameter mode_t MODE = OFF) (input logic [WIDTH-1:0] a, output logic y);
  int count = WIDTH;
  assign y = ^a ^ (MODE == ON);
endmodule
EOF

# The module is used before its file is analysed again and the package it
# depends on has changed
nvc -a pack.sv top.sv sub.sv -e vreana1 -r | grep "0 3"
sed 's/WIDTH = 3/WIDTH = 4/' pack.sv > pack4.sv
nvc -a pack4.sv top.sv sub.sv -e vreana1 -r | grep "1 4"

# Also with separate commands
nvc -a pack.sv
nvc -a top.sv
nvc -a sub.sv
nvc -e vreana1 -r | grep "0 3"

# Still an error if the module is not analysed again
nvc -a pack4.sv
nvc -a top.sv
! nvc -e vreana1 2> err.log
grep "outdated and needs to be reanalysed" err.log
