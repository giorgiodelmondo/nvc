-- A signal is active when it is forced or released
entity signal40 is
end entity;

architecture test of signal40 is
    signal a, s, u : bit;
    signal n : natural := 0;
begin
    s <= a;

    process is
    begin
        wait on u'transaction;
        n <= n + 1;
    end process;

    process is
    begin
        wait for 1 ns;
        assert a = '0' and s = '0' severity failure;
        s <= force '1';
        u <= force '1';
        assert s = '0' severity failure;
        wait for 0 ns;
        assert s'active and u'active severity failure;
        assert a = '0' and s = '1' and u = '1' severity failure;
        wait for 1 ns;
        assert s'last_active = 1 ns severity failure;
        s <= release;
        u <= release;
        wait for 0 ns;
        assert s'active and u'active severity failure;
        assert a = '0' and s = '0' severity failure;
        wait for 1 ns;
        assert n = 2 report natural'image(n) severity failure;
        wait;
    end process;
end architecture;
