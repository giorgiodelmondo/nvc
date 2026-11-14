package json2_pack is
    type rec_t is record
        x : bit;
        y : integer;
    end record;
end package;

-------------------------------------------------------------------------------

use work.json2_pack.all;

entity json2_sub is
    port ( i  : in bit;
           o  : out bit;
           io : inout bit;
           b  : buffer bit;
           l  : linkage bit;
           r  : in rec_t;
           ro : out rec_t );
end entity;

architecture test of json2_sub is
    signal s : bit;
begin

    s  <= i;
    o  <= s;
    b  <= not i;
    ro <= r;

end architecture;

-------------------------------------------------------------------------------

use work.json2_pack.all;

entity json2 is
end entity;

architecture test of json2 is
    signal i, o, io, b, l : bit;
    signal r, ro          : rec_t;
begin

    uut: entity work.json2_sub
        port map ( i, o, io, b, l, r, ro );

end architecture;
