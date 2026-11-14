entity descloc3 is
end entity;

library ieee;
use ieee.std_logic_1164.all;

architecture test of descloc3 is
    component descloc3_mod is
        port ( clk : in std_logic;
               q   : out std_logic );
    end component;

    signal clk, q : std_logic := '0';
begin

    u: component descloc3_mod
        port map ( clk, q );

end architecture;
