-- S'DELAYED(T) has the initial value of S for the first T
entity delayed5_sub is
    port ( p : in bit_vector(1 to 3);
           q : in integer );
end entity;

architecture test of delayed5_sub is
begin
    process is
    begin
        assert p'delayed(5 ns) = "101";
        assert q'delayed(5 ns) = 7;
        wait for 2 ns;
        assert p'delayed(5 ns) = "101" report "port, array";
        assert q'delayed(5 ns) = 7 report "port, scalar";
        wait for 10 ns;
        assert p'delayed(5 ns) = "011";
        assert q'delayed(5 ns) = 8;
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity delayed5 is
end entity;

architecture test of delayed5 is
    type rec is record
        a : integer;
        b : bit_vector(1 to 2);
    end record;

    signal s : bit := '1';
    signal n : integer := 42;
    signal v : bit_vector(1 to 3) := "101";
    signal r : rec := (5, "10");
    signal i : integer := 7;
begin
    u : entity work.delayed5_sub port map (v, i);

    v <= "011" after 1 ns;
    i <= 8 after 1 ns;

    process is
    begin
        s <= '0' after 1 ns;
        n <= 1 after 1 ns;
        r <= (6, "01") after 1 ns;
        wait for 2 ns;
        assert s = '0' and n = 1 and r = (6, "01");
        assert s'delayed(10 ns) = '1' report "scalar";
        assert n'delayed(10 ns) = 42 report "integer";
        assert v'delayed(10 ns) = "101" report "array";
        assert v(2 to 3)'delayed(10 ns) = "01" report "slice";
        assert r.b'delayed(10 ns) = "10" report "field";
        assert r'delayed(10 ns) = (5, "10") report "record";
        wait for 10 ns;
        assert s'delayed(10 ns) = '0';
        assert n'delayed(10 ns) = 1;
        assert v'delayed(10 ns) = "011";
        assert v(2 to 3)'delayed(10 ns) = "11";
        assert r'delayed(10 ns) = (6, "01");
        wait;
    end process;
end architecture;
