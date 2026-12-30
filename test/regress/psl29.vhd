entity psl29 is
end entity;

architecture test of psl29 is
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

    -- Includes the current cycle
    -- psl event1: assert always (r -> next_event(a) (r));
    -- psl event2: assert always (r -> next_event(b) (a));
    -- psl event3: assert always (r -> next_event(a)[2] (next (a = '0')));
    -- psl event4: assert next_event!(b)[4] (a = '0');
    -- psl event5: assert always (r -> next_event(a and b) (a before! z));
    -- psl event6: assert next_event(b)[2] ((next b) and (next[2] (a)));

    -- The event does not happen again
    -- psl event7: assert next_event(r)[3] (z);
    -- psl event8: assert always (r -> next_event(z) (z = '0'));

end architecture;
