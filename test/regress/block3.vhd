-- Implicit signals in the port map of a block
entity block3 is
end entity;

architecture test of block3 is
    signal s, d2 : natural;
    signal nq, nd : natural := 0;
begin
    s <= 1 after 20 ns;

    b : block is
        port ( q : in boolean; d : in natural; t : in bit );
        port map ( q => s'quiet(10 ns), d => s'delayed(3 ns),
                   t => s'transaction );
        signal t0 : bit;
    begin
        process (q) is
        begin
            nq <= nq + 1;
        end process;

        process (d) is
        begin
            d2 <= d;
        end process;

        process is
        begin
            wait for 19 ns;
            t0 <= t;
            wait for 2 ns;
            assert t /= t0 severity failure;
            wait;
        end process;
    end block;

    process is
    begin
        wait for 21 ns;
        assert d2 = 0 severity failure;
        wait for 3 ns;
        assert d2 = 1 severity failure;
        wait for 50 ns;
        assert nq = 3 report integer'image(nq) severity failure;
        wait;
    end process;
end architecture;
