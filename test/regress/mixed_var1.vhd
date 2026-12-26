entity mixed_var1 is
end entity;

library ieee;
use ieee.std_logic_1164.all;

architecture test of mixed_var1 is
    component varmod is
        port ( s : in std_logic;
               y : out std_logic;
               z : out std_logic;
               w : out std_logic_vector(3 downto 0);
               n : out std_logic );
    end component;

    signal s, y, z, n : std_logic := '0';
    signal w          : std_logic_vector(3 downto 0);
begin

    u: component varmod port map ( s, y, z, w, n );

    test: process is
    begin
        wait for 1 ns;
        assert y = '0' report std_logic'image(y) severity failure;
        assert z = '1' report std_logic'image(z) severity failure;
        assert w = "0101" report to_string(w) severity failure;
        assert n = '1' report std_logic'image(n) severity failure;
        s <= '1';
        wait for 1 ns;
        assert y = '1' report std_logic'image(y) severity failure;
        assert z = '0' report std_logic'image(z) severity failure;
        assert w = "1010" report to_string(w) severity failure;
        assert n = '0' report std_logic'image(n) severity failure;
        s <= 'Z';
        wait for 1 ns;
        assert y = 'Z' report std_logic'image(y) severity failure;
        assert w = "ZUZU" report to_string(w) severity failure;
        wait;
    end process;

end architecture;
