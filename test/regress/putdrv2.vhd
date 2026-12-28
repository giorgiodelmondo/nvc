-- Transactions on signals driven by a Verilog continuous assignment
library ieee;
use ieee.std_logic_1164.all;

entity putdrv2 is
end entity;

architecture test of putdrv2 is
    component putdrv2_sub is
        port (
            a, b : in std_logic;
            o    : out std_logic;
            v    : out std_logic_vector(3 downto 0) );
    end component;

    signal a, b, o : std_logic := '0';
    signal v       : std_logic_vector(3 downto 0);
    signal d       : std_logic_vector(3 downto 0);
    signal events  : natural := 0;
    signal active  : natural := 0;
begin

    uut: component putdrv2_sub port map (a, b, o, v);

    d <= v'delayed(1 ns);

    process (o) is
    begin
        if o'event then
            events <= events + 1;
        end if;
    end process;

    process (o'transaction) is
    begin
        if o'active and now > 0 ns then
            active <= active + 1;
        end if;
    end process;

    process is
    begin
        wait for 1 ns;
        assert o = '0';
        a <= '1';                       -- Active without an event
        wait for 2 ns;
        assert o = '0' and v = "1000" and d = "1000";
        b <= '1';
        wait for 0 ns;
        wait for 0 ns;
        wait for 0 ns;
        assert v = "1110" and d = "1000";
        assert o = '1' and o'last_value = '0';
        assert o'last_event = 0 ns;
        wait for 2 ns;
        assert d = "1110";
        a <= '0';
        wait for 2 ns;
        b <= 'U';
        wait for 2 ns;
        assert o = '0' and v = "0U00";
        assert events = 3 and active = 2
            report integer'image(events) & " " & integer'image(active);
        wait;
    end process;

end architecture;
