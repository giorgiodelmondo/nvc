set -xe

pwd
which nvc

cat >sva3.sv <<EOF
module sub(input logic clk, a);
  assert property (@(posedge clk) a |=> a);
  c1: cover property (@(posedge clk) a) \$display("FAILED");
endmodule

module sva3;
  logic clk = 0;
  sub u1(clk, 1'b1), u2(clk, 1'b0);
  initial #1 clk = 1;
  assume property (@(posedge clk) clk);
endmodule
EOF

# One warning for each file and one each time the design is loaded
nvc -a sva3.sv 2>err1
test $(grep -c "concurrent assertion" err1) -eq 1
grep "3 concurrent assertions in this file are not checked" err1

nvc -e sva3 2>err2
test ! -s err2

nvc -r sva3 2>err3
test $(grep -c "concurrent assertion" err3) -eq 1
grep "5 concurrent assertions in the design are not checked" err3

nvc -e sva3 -r 2>err4
test $(grep -c "concurrent assertion" err4) -eq 1

nvc -e --no-save sva3 -r 2>err5
test $(grep -c "concurrent assertion" err5) -eq 1

# The option for elaboration is stored with the design
nvc -e --no-assertions sva3
nvc -r sva3 2>err6
test ! -s err6

nvc -a --no-assertions sva3.sv -e sva3 -r 2>err7
test ! -s err7
