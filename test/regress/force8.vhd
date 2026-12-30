-- Forcing an input port must not change the actual signal or the ports
-- of other instances connected to the same signal
entity force8_leaf is
    port ( i : in integer; o : out integer );
end entity;

architecture test of force8_leaf is
begin
    o <= i * 10;
end architecture;

entity force8_sub is
    port ( i : in integer;
           v : in bit_vector(3 downto 0);
           o : out integer;
           w : out bit_vector(3 downto 0) );
end entity;

architecture test of force8_sub is
begin
    leaf_i: entity work.force8_leaf port map ( i, o );
    w <= v;

    g: if true generate
        process is
        begin
            wait for 10 ns;
            i <= force in 7;
            v(1) <= force in '1';
            wait for 1 ns;
            assert i = 7;
            assert v = "0010";
            wait for 1 ns;
            i <= release in;
            v(1) <= release in;
            wait;
        end process;
    end generate;
end architecture;

entity force8 is
end entity;

architecture test of force8 is
    signal s, y1, y2, y3 : integer := 1;
    signal v, w          : bit_vector(3 downto 0);
begin
    u1: entity work.force8_leaf port map ( s, y1 );
    u2: entity work.force8_leaf port map ( s, y2 );
    u3: entity work.force8_sub port map ( s, v, y3, w );

    process is
        alias u1_i is << signal u1.i : integer >>;
    begin
        wait for 1 ns;
        assert y1 = 10 and y2 = 10 and y3 = 10;

        u1_i <= force 5;
        wait for 1 ns;
        assert u1_i = 5;
        assert y1 = 50;
        assert y2 = 10;
        assert y3 = 10;
        assert s = 1;

        -- The actual signal can change while the port is forced
        s <= 2;
        wait for 1 ns;
        assert y1 = 50;
        assert y2 = 20;
        assert y3 = 20;

        u1_i <= release;
        wait for 1 ns;
        assert y1 = 20;
        assert u1_i = 2;

        wait for 7500 ps;           -- 11.5 ns
        report integer'image(y3);
        assert y3 = 70;
        assert w = "0010";
        assert s = 2;
        assert v = "0000";
        assert y1 = 20 and y2 = 20;
        wait for 1 ns;
        assert y3 = 20;
        assert w = "0000";
        wait;
    end process;
end architecture;
