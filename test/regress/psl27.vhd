entity psl27 is
end entity;

architecture test of psl27 is
    signal clk        : bit;
    signal r, a, b, z : bit;

    -- Cycle                       0123456789
    constant seq_r : bit_vector := "0100001000";
    constant seq_a : bit_vector := "0111011001";
    constant seq_b : bit_vector := "0010000100";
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

    -- psl and1: assert always (r -> (a = '1' and next b));
    -- psl and2: assert always (r -> ((next b) and r = '1'));
    -- psl and3: assert always (r -> ((next b) and (next[4] (r or a))));
    -- psl and4: assert always (r -> ((next b) and (a before b)));
    -- psl and5: assert always ((r -> next b) and (b -> next[4] (z = '0')));
    -- psl and6: assert always (z = '0' or ((next z) and (next[2] (z))));
    -- psl and7: assert always ((next (z = '0')) and (r -> a)) sync_abort z;

    -- psl suffix1: assert always {r; b} |-> (z = '0' until r);
    -- psl suffix2: assert always {r; b[*1 to 2]} |-> next[2] (z = '0');

end architecture;
