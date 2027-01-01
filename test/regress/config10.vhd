-- The configuration is used when generics are set on the command line

entity sub is
    generic ( n : integer := 0 );
    port ( o : out integer );
end entity;

architecture first of sub is
begin
    o <= 100 + n;
end architecture;

architecture second of sub is
begin
    o <= 200 + n;
end architecture;

architecture last of sub is
begin
    o <= 300 + n;
end architecture;

-------------------------------------------------------------------------------

entity config10_ent is
    generic ( g : integer := 1; h : integer := 2 );
end entity;

architecture test of config10_ent is
    component sub is
        generic ( n : integer := 0 );
        port ( o : out integer );
    end component;

    signal a, b, c, d : integer;

    for u3 : sub use entity work.sub(first);
begin
    u1 : sub port map ( a );
    u2 : sub generic map ( n => g ) port map ( b );
    u3 : sub generic map ( n => h ) port map ( c );

    g1 : for i in 1 to 1 generate
        u4 : sub port map ( d );
    end generate;

    check : process is
    begin
        wait for 1 ns;
        assert g = 5;
        assert a = 207 report integer'image(a);
        assert b = 105 report integer'image(b);
        assert c = 102 report integer'image(c);
        assert d = 200 report integer'image(d);
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

configuration config10 of config10_ent is
    for test
        for u1 : sub use entity work.sub(second); end for;
        for u2 : sub use entity work.sub(first); end for;
        for g1
            for u4 : sub use entity work.sub(second); end for;
        end for;
    end for;
end configuration;
