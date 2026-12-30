entity psl28 is
end entity;

architecture test of psl28 is
    signal clk        : bit;
    signal r, a, b, z : bit;

    -- Cycle                       0123456789
    constant seq_r : bit_vector := "0100001000";
    constant seq_a : bit_vector := "0111011001";
    constant seq_b : bit_vector := "0011000100";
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

    -- Fails in cycle 7
    -- psl and1: assert always (r -> ((next a) and (next[2] (z = '0')))) report "and1";

    -- Fails in cycles 3 and 8
    -- psl and2: assert always (r -> ((next b) and (next[2] (z)))) report "and2";

    -- Fails in cycles 1 and 6
    -- psl and3: assert always (r -> (b = '1' and next a)) report "and3";

    -- Fails in cycle 6
    -- psl and4: assert next[6] ((next a) and b = '1') report "and4";

    -- Fails in cycle 7 for the left operand and at the end for the right
    -- psl and5: assert next[6] ((next a) and (z = '0' until! z)) report "and5";

    -- The left operand matches in cycles 2 and 3 and the right one fails
    -- in both
    -- psl suffix1: assert always {r; b[*1 to 2]} |-> a = '0' or r = '1' report "suffix1";

end architecture;
