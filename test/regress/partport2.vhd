entity partport2_sub is
    port ( v : in bit_vector(0 to 3);
           w : out bit_vector(0 to 3);
           z : in bit_vector(0 to 3) := "0000" );
end entity;

architecture test of partport2_sub is
begin
end architecture;

-------------------------------------------------------------------------------

entity partport2 is
end entity;

architecture test of partport2 is
    signal x, y, o : bit;
    signal q       : bit_vector(0 to 1);
begin

    u1: entity work.partport2_sub
        port map (
            v(0)      => x,
            v(1)      => y,
            v(1 to 2) => q,      -- Error, second association of V(1)
            v(3)      => x,
            w(1)      => o,      -- Warning
            z(1)      => x );    -- Warning

    u2: entity work.partport2_sub
        port map (
            v(0) => x,           -- Error, no actual for V(1) and V(2)
            v(3) => y );

end architecture;
