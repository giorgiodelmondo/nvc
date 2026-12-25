entity tclalias1_sub is
    generic ( WIDTH : positive );
    port ( v : in bit_vector(WIDTH - 1 downto 0);
           b : in bit;
           u : in bit_vector );
end entity;

architecture test of tclalias1_sub is
begin
end architecture;

-------------------------------------------------------------------------------

entity tclalias1 is
end entity;

architecture test of tclalias1 is
    signal s : bit_vector(7 downto 0) := X"A5";
begin
    -- The first two ports are collapsed with parts of the signal
    uut: entity work.tclalias1_sub
        generic map ( WIDTH => 4 )
        port map ( v => s(3 downto 0), b => s(7), u => s(6 downto 4) );
end architecture;
