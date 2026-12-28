set -xe

pwd
which nvc

# Only constructs which are not supported give a warning
cat >sva3.sv <<EOT
module sub(input logic clk, a);
  assert property (@(posedge clk) a until a);
  c1: cover property (@(posedge clk) a [=1]) \$display("FAILED");
  fail: assert property (@(posedge clk) !a);
endmodule

module sva3;
  logic clk = 0;
  sub u1(clk, 1'b1), u2(clk, 1'b0);
  initial #1 clk = 1;
  assume property (@(posedge clk) nexttime clk);
endmodule
EOT

# One warning for each file and one each time the design is loaded
nvc -a sva3.sv 2>err1
test $(grep -c "concurrent assertion" err1) -eq 1
grep "3 concurrent assertions in this file are not checked, the first one: until is not supported" err1

nvc -e sva3 2>err2
test $(grep -ci assertion err2) -eq 0

! nvc -r sva3 2>err3
test $(grep -c "concurrent assertion" err3) -eq 1
grep "5 concurrent assertions in the design are not checked" err3
grep "assertion fail failed in instance :sva3:u1" err3

! nvc -e sva3 -r 2>err4
test $(grep -c "concurrent assertion" err4) -eq 1

! nvc -e --no-save sva3 -r 2>err5
test $(grep -c "concurrent assertion" err5) -eq 1

# The option for elaboration is stored with the design
nvc -e --no-assertions sva3
nvc -r sva3 2>err6
test $(grep -ci assertion err6) -eq 0

nvc -a --no-assertions sva3.sv -e sva3 -r 2>err7
test $(grep -ci assertion err7) -eq 0

# The same when the module is in a VHDL design
cat >vhd.vhd <<EOT
library ieee;
use ieee.std_logic_1164.all;

entity vhd is
end entity;

architecture test of vhd is
    component sub is
        port ( clk, a : in std_logic );
    end component;
    signal clk, a : std_logic := '0';
begin
    u : component sub port map ( clk, a );
    clk <= '1' after 1 ns;
    a <= '1' after 1 ns, '0' after 2 ns;
end architecture;
EOT
sed -e 's/(@(posedge clk) !a)/(@(posedge clk) a)/' <sva3.sv >sub.sv
nvc -a sub.sv vhd.vhd
nvc -e vhd -r 2>err8 && exit 1
grep "1ns.*assertion fail failed" err8
nvc -e --no-assertions vhd -r 2>err9
test $(grep -ci assertion err9) -eq 0
