-- The bounds of an unconstrained port come from the actual or from the index
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package conv28_pack is
    type slv_array is array (natural range <>) of std_logic_vector(7 downto 0);

    function to_slv (n, size : natural) return std_logic_vector;
end package;

package body conv28_pack is
    function to_slv (n, size : natural) return std_logic_vector is
    begin
        return std_logic_vector(to_unsigned(n, size));
    end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.conv28_pack.all;

entity conv28_sub is
    port ( i : in slv_array;
           o : out unsigned );
end entity;

architecture test of conv28_sub is
begin
    process is
    begin
        assert o'length = 5 and o'left = 4 and o'right = 0 severity failure;
        assert i'length = 2 severity failure;
        o <= to_unsigned(9, o'length);
        wait for 2 ns;
        assert i(0) = X"07" and i(1) = X"2a" severity failure;
        wait;
    end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.conv28_pack.all;

entity conv28 is
end entity;

architecture test of conv28 is
    signal n : natural := 1;
    signal s : std_logic_vector(4 downto 0);
begin
    u : entity work.conv28_sub
        port map ( i(0) => to_slv(n, 8),
                   i(1) => X"2a",
                   std_logic_vector(o) => s );

    process is
    begin
        wait for 1 ns;
        assert s = "01001" severity failure;
        n <= 7;
        wait;
    end process;
end architecture;
