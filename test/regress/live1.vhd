library ieee;
use ieee.std_logic_1164.all;

entity live1_sub is
    port ( i  : in std_logic;
           o  : out std_logic;
           io : inout std_logic;
           b  : buffer std_logic );
end entity;

architecture test of live1_sub is
    signal s : std_logic;
begin

    s <= i;
    o <= s;
    b <= not i;

end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;

entity live1 is
end entity;

architecture test of live1 is
    signal i, o, io, b, vo : std_logic;

    component live1_v is
        port ( i : in std_logic;
               o : out std_logic );
    end component;
begin

    uut: entity work.live1_sub
        port map ( i, o, io, b );

    vlog: component live1_v
        port map ( i, vo );

end architecture;
