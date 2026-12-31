-- Activity of a signal driven through a port when the value is unchanged
entity signal39_sub is
    port ( q : out natural := 2 );
end entity;

architecture test of signal39_sub is
begin
    process is
    begin
        q <= 2;
        wait for 1 ns;
        q <= 2;
        wait;
    end process;
end architecture;

entity signal39 is
end entity;

architecture test of signal39 is
    type nat_vector is array (natural range <>) of natural;

    function sum (a : nat_vector) return natural is
        variable r : natural := 0;
    begin
        for i in a'range loop
            r := r + a(i);
        end loop;
        return r;
    end function;

    signal s : sum natural := 1;
    signal t : natural;
    signal n, m : natural := 0;
begin
    u1 : entity work.signal39_sub port map ( s );
    u2 : entity work.signal39_sub port map ( t );

    process is
    begin
        wait on s'transaction;
        n <= n + 1;
    end process;

    process is
    begin
        wait on t'transaction;
        assert t'active severity failure;
        m <= m + 1;
    end process;

    process is
    begin
        wait for 2 ns;
        assert s = 2 and t = 2 severity failure;
        assert n = 2 report natural'image(n) severity failure;
        assert m = 2 report natural'image(m) severity failure;
        assert t'last_active = 1 ns severity failure;
        wait;
    end process;
end architecture;
