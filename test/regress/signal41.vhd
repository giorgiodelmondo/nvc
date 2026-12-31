-- Null transactions at any position of a waveform
entity signal41 is
end entity;

architecture test of signal41 is
    type nat_vector is array (natural range <>) of natural;

    function sum (a : nat_vector) return natural is
        variable r : natural := 100 * a'length;
    begin
        for i in a'range loop
            r := r + a(i);
        end loop;
        return r;
    end function;

    signal b, c : sum natural bus := 0;
    signal r : sum natural register := 0;
begin
    process is
    begin
        b <= 1 after 1 ns, null after 3 ns, 2 after 5 ns;
        r <= 1 after 1 ns, null after 3 ns, 2 after 5 ns;
        c <= null, 7 after 2 ns, null after 3 ns;
        wait for 10 ns;
        b <= null after 1 ns;
        b <= transport 5 after 2 ns;
        wait;
    end process;

    process is
    begin
        wait for 0 ns;
        assert b = 100 and r = 100 and c = 0 severity failure;
        wait for 2 ns;
        assert b = 101 and r = 101 severity failure;
        wait for 0 ns;
        assert c = 107 severity failure;
        wait for 2 ns;
        assert b = 0 and r = 101 and c = 0 severity failure;
        wait for 2 ns;
        assert b = 102 and r = 102 severity failure;
        wait for 5 ns;              -- 11 ns
        wait for 0 ns;
        assert b = 0 severity failure;
        wait for 1500 ps;
        assert b = 105 severity failure;
        wait;
    end process;
end architecture;
