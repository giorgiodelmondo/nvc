set -xe

# Without --std a design is elaborated with the standard it was analysed
# with, also when the library is opened before the first unit is read

cat > top.vhd <<'END'
library ieee;
use ieee.std_logic_1164.all;

entity top is
end entity;

architecture test of top is
    component inv is
        port ( a : in std_logic;
               b : out std_logic );
    end component;

    signal x : std_logic := '0';
    signal y : std_logic;
begin
    u : inv port map (x, y);

    process is
    begin
        wait for 1 ns;
        assert y = '1' severity failure;
        report "PASSED";
        wait;
    end process;
end architecture;
END

cat > inv.v <<'END'
module inv(input a, output b);
  assign b = ~a;
endmodule

module glbl;
endmodule
END

# The standard selected for a Verilog unit has no meaning
for std in 1993 2002 2008 2019; do
   nvc --std=2008 --work=lib$std -a inv.v
   nvc --std=$std --work=lib$std -a top.vhd
   nvc --work=lib$std -e top -r > out 2>&1
   grep PASSED out
   nvc --work=lib$std -e glbl top -r > out 2>&1
   grep PASSED out
   nvc --std=$std --work=lib$std -e top -r > out 2>&1
   grep PASSED out
done

# An older standard is still an error for VHDL
nvc --std=1993 --work=lib2008 -e top > out 2>&1 && exit 1
grep "more recent" out
