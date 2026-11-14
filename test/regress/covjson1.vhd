library ieee;
use ieee.std_logic_1164.all;

entity covjson1_sub is
    port ( a      : in std_logic;
           \y"q\  : out std_logic );
end entity;

architecture test of covjson1_sub is
begin
    \y"q\ <= a;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;

entity covjson1 is
end entity;

architecture test of covjson1 is
    signal \odd\\name\ : std_logic := '0';
    signal k           : std_logic;
begin

    u: entity work.covjson1_sub
        port map ( a => '1', \y"q\ => k );

    process is
    begin
        \odd\\name\ <= '1';
        if k = '1' then
            wait for 1 ns;
        end if;
        wait;
    end process;

end architecture;
