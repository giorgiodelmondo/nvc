entity conv26_sub is
    port ( i : in bit; n : in integer; r : in real; o : out boolean );
end entity;
architecture test of conv26_sub is
begin
    process is
    begin
        wait for 1 ns;
        assert i = '0' and n = -5 and r = 2.5 severity failure;
        o <= true;
        wait for 1 ns;
        assert i = '1' and n = 7 and r = 0.5 severity failure;
        wait;
    end process;
end architecture;
entity conv26 is
end entity;
architecture test of conv26 is
    component unbound is
        port ( i : in bit );
    end component;
    signal b : bit := '1';
    signal n : integer := 5;
    signal r : real := -2.5;
    signal q : boolean;
begin
    u1 : entity work.conv26_sub
        port map ( i => "not"(b), n => "-"(n), r => "abs"(r), "not"(o) => q );
    u2 : component unbound port map ( i => "not"(b) );
    process is
    begin
        wait for 0 ns;
        wait for 0 ns;
        assert q severity failure;
        wait for 1500 ps;
        assert not q severity failure;
        b <= '0';
        n <= -7;
        r <= 0.5;
        wait;
    end process;
end architecture;
