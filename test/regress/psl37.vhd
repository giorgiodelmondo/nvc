entity psl37 is
end entity;

architecture test of psl37 is
    signal clk        : bit;
    signal r, a, b, z : bit;

    -- Cycle                       0123456789
    constant seq_r : bit_vector := "0100001000";
    constant seq_a : bit_vector := "0110001001";
    constant seq_b : bit_vector := "0001001000";
begin

    stim: process is
    begin
        for i in seq_r'range loop
            r <= seq_r(i);
            a <= seq_a(i);
            b <= seq_b(i);
            wait for 5 ns;
            clk <= '1';
            wait for 5 ns;
            clk <= '0';
        end loop;
        wait;
    end process;

    -- psl default clock is clk'event and clk = '1';

    -- The current cycle is included
    -- psl event1: assert always (r -> eventually! a);
    -- psl event2: assert always (b -> eventually! {b});
    -- psl event3: assert always (r -> eventually! {a : b});
    -- psl event4: assert eventually! {a; a; b};
    -- psl event5: assert always (a -> (z = '0' and eventually! a));

end architecture;
