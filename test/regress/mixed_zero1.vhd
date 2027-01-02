-- The value that an input of a Verilog module has from VHDL is an event at
-- time zero also if nothing drives it
entity mixed_zero1 is
end entity;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

architecture test of mixed_zero1 is
    component zsub is
        port (
            a : in std_logic;
            v : in std_logic_vector(3 downto 0);
            r : in std_logic;
            y1 : out std_logic;
            y2 : out std_logic_vector(3 downto 0);
            y3, y4 : out std_logic;
            edges, changes : out std_logic_vector(31 downto 0) );
    end component;

    type slv4_array is array (natural range <>) of std_logic_vector(3 downto 0);
    type slv32_array is array (natural range <>) of std_logic_vector(31 downto 0);

    signal init         : std_logic := '1';
    signal vinit        : std_logic_vector(3 downto 0) := X"5";
    signal driven       : std_logic;
    signal zero         : std_logic := '0';
    signal unset        : std_logic;
    signal y1, y3, y4   : std_logic_vector(1 to 5);
    signal y2           : slv4_array(1 to 5);
    signal edges, chg   : slv32_array(1 to 5);
begin
    driven <= '1';

    -- Initial value of a signal
    u1: component zsub
        port map (init, vinit, init, y1(1), y2(1), y3(1), y4(1),
                  edges(1), chg(1));

    -- Constant
    u2: component zsub
        port map ('1', X"5", '1', y1(2), y2(2), y3(2), y4(2),
                  edges(2), chg(2));

    -- Driven in the first cycle
    u3: component zsub
        port map (driven, vinit, driven, y1(3), y2(3), y3(3), y4(3),
                  edges(3), chg(3));

    -- No rising edge
    u4: component zsub
        port map (zero, vinit, zero, y1(4), y2(4), y3(4), y4(4),
                  edges(4), chg(4));

    -- No value
    u5: component zsub
        port map (unset, vinit, unset, y1(5), y2(5), y3(5), y4(5),
                  edges(5), chg(5));

    check: process is
    begin
        wait for 1 ns;
        for i in 1 to 3 loop
            assert y1(i) = '1';
            assert y3(i) = '1';
            assert y4(i) = '1';
            assert edges(i) = X"00000001";
            assert chg(i) = X"00000001";
        end loop;
        for i in 1 to 4 loop
            assert y2(i) = X"A";
        end loop;
        assert y1(4) = '0';
        assert y4(4) = '0';
        assert edges(4) = X"00000000";
        assert chg(4) = X"00000001";
        assert edges(5) = X"00000000";
        -- A later change is seen once
        init <= '0';
        wait for 1 ns;
        init <= '1';
        wait for 1 ns;
        assert y1(1) = '1';
        assert edges(1) = X"00000002";
        assert chg(1) = X"00000003";
        wait;
    end process;
end architecture;
