-- An architecture named in an instantiation or a binding need not have been
-- analysed before the instance, LRM 08 section 7.3.2.2
entity latesub is
    generic ( depth : natural := 0 );
    port ( o : out integer );
end entity;

entity latearch1 is
end entity;

architecture test of latearch1 is
    component comp is
        port ( o : out integer );
    end component;

    for all : comp use entity work.latesub(late);

    signal x, y, z : integer;
begin

    u1: component comp port map ( x );
    u2: entity work.latesub(other) port map ( y );
    u3: entity work.latesub(recur) generic map ( 3 ) port map ( z );

    check: process is
    begin
        wait for 1 ns;
        assert x = 1 severity failure;
        assert y = 2 severity failure;
        assert z = 103 severity failure;
        wait;
    end process;

end architecture;

architecture late of latesub is
begin
    o <= 1;
end architecture;

architecture other of latesub is
begin
    o <= 2;
end architecture;

architecture recur of latesub is
    signal s : integer;
begin

    leaf: if depth = 0 generate
        o <= 100;
    end generate;

    more: if depth > 0 generate
        u: entity work.latesub(recur)
            generic map ( depth - 1 )
            port map ( s );
        o <= s + 1;
    end generate;

end architecture;

-- This one must not be chosen
architecture last of latesub is
begin
    o <= 3;
end architecture;
