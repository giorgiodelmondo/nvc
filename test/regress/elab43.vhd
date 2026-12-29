-- An architecture which instantiates its own entity with expressions of its
-- own ports in the port map
entity elab43_sub is
    generic ( depth : natural );
    port ( a : in integer := 0;
           v : in bit_vector(1 to 2);
           o : out integer := 0 );
end entity;

architecture test of elab43_sub is
begin
    g : if depth > 0 generate
        signal t : integer := 0;
    begin
        u : entity work.elab43_sub
            generic map ( depth => depth - 1 )
            port map ( a => a + 1, v => not v, o => t );
        o <= t * 2 + bit'pos(v(1));
    end generate;

    l : if depth = 0 generate
        o <= a;
    end generate;
end architecture;

-------------------------------------------------------------------------------

entity elab43 is
end entity;

architecture test of elab43 is
    signal a, o : integer := 0;
    signal v : bit_vector(1 to 2);
begin
    u : entity work.elab43_sub
        generic map ( 3 ) port map ( a, v, o );

    process is
    begin
        wait for 1 ns;
        assert o = 26 report integer'image(o);
        a <= 5;
        v <= "11";
        wait for 1 ns;
        assert o = 69 report integer'image(o);
        wait;
    end process;
end architecture;
