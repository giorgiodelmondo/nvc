package partport_pkg is
    type rec is record
        a, b : bit;
        c    : bit_vector(1 downto 0);
    end record;
end package;

use work.partport_pkg.all;

entity partport_sub is
    port ( r : in rec;
           d : in rec := ('0', '1', "10");
           o : out rec );
end entity;

architecture test of partport_sub is
begin
    o <= (r.b, d.b, d.c);
end architecture;

-------------------------------------------------------------------------------

use work.partport_pkg.all;

entity partport is
end entity;

architecture test of partport is
    signal s, x : bit := '1';
begin
    u : entity work.partport_sub
        port map ( r.a => s,            -- Error: no actual for r.b
                   d.a => s,            -- OK, has a default
                   o.b => x );          -- OK
end architecture;
