entity psl30 is
end entity;

architecture test of psl30 is
    signal clk        : bit;
    signal r, a, b, z : bit;

    -- Cycle                       0123456789
    constant seq_r : bit_vector := "0100001000";
    constant seq_a : bit_vector := "0101001010";
    constant seq_b : bit_vector := "0001001101";
begin

    stim: process is
    begin
        for i in seq_r'range loop
            r <= seq_r(i);
            a <= seq_a(i);
            b <= seq_b(i);
            wait for 5 ns;              -- Cycle N is at N * 10 + 5 ns
            clk <= '1';
            wait for 5 ns;
            clk <= '0';
        end loop;
        wait;
    end process;

    -- psl default clock is clk'event and clk = '1';

    -- Fails in cycles 3 and 6
    -- psl event1: assert always (r -> next_event(b) (a = '0')) report "event1";

    -- Fails in cycle 7
    -- psl event2: assert next_event(b)[3] (a) report "event2";

    -- Fails in cycles 4 and 9
    -- psl event3: assert always (r -> next_event(a)[2] (next a)) report "event3";

    -- Fail at the end of the simulation
    -- psl event4: assert always (r -> next_event!(z) (z)) report "event4";
    -- psl event5: assert next_event!(r)[3] (r) report "event5";

end architecture;
