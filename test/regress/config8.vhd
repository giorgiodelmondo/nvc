-- Use clause in a block configuration and visibility of the names which are
-- declared in the entity and the architecture
package config8_pkg is
    constant k : integer := 7;
end package;

entity config8_sub is
    generic ( g : integer := 1; h : integer := 1 );
    port ( x : in integer; y : out integer );
end entity;
architecture test of config8_sub is
begin
    y <= x * g + h;
end architecture;

entity config8_ent is
    generic ( one : integer := 1 );
end entity;
architecture test of config8_ent is
    component comp is
    end component;
    component comp2 is
        port ( i : in integer; o : out integer );
    end component;
    signal   a : integer := 10;
    signal   b : integer;
    type int_array is array (natural range <>) of integer;
    signal   q : int_array(0 to 2);
begin

    u: comp;

    gen: for i in 0 to 2 generate
        u2: comp2 port map ( a, q(i) );
    end generate;

    tst: process
    begin
        wait for 1 ns;
        assert b = 71 severity failure;
        assert q = (11, 21, 11) severity failure;
        a <= 2;
        wait for 1 ns;
        assert b = 15 severity failure;
        assert q = (3, 5, 3) severity failure;
        wait;
    end process;

end architecture;

configuration config8 of config8_ent is
    for test
        use work.config8_pkg.k;
        for u : comp
            use entity work.config8_sub(test)
                generic map ( g => k )
                port map ( x => a, y => b );
        end for;
        for gen(one)
            for u2 : comp2
                use entity work.config8_sub(test)
                    generic map ( g => one + 1 )
                    port map ( x => i, y => o );
            end for;
        end for;
        for gen(0)
            for all : comp2
                use entity work.config8_sub(test) port map ( x => i, y => o );
            end for;
        end for;
        for gen(q'right)
            for all : comp2
                use entity work.config8_sub(test) port map ( x => i, y => o );
            end for;
        end for;
    end for;
end configuration;
