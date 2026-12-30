entity psl34 is
end entity;

architecture test of psl34 is
    signal clk        : bit;
    signal r, a, b, z : bit;

    -- Cycle                       0123456789
    constant seq_r : bit_vector := "0100010000";
    constant seq_a : bit_vector := "0011001100";
    constant seq_b : bit_vector := "0000101010";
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

    -- Covered in cycles 4 and 6
    -- psl cover1: cover {r; a[*]; b} report "cover1";

    -- Covered in cycle 6
    -- psl cover2: cover {r; a[*0 to 1]; b} report "cover2";

    -- Covered in cycles 4 and 6
    -- psl cover3: cover {r; b[->]} report "cover3";

    -- Covered in cycles 1 and 5
    -- psl cover4: cover {a[*0 to 2]; r} report "cover4";

    -- Covered only once in cycles 4, 6 and 8
    -- psl cover5: cover {[*]; b} report "cover5";

    -- Fails in cycles 4 and 8
    -- psl weak1: assert always (r -> {r; a[*2 to 3]; z}) report "weak1";

    -- Fails in cycles 5 and 9
    -- psl weak2: assert always {r} |=> {a[*]; b = '1' and a = '0'; z} report "weak2";

    -- Fails in cycles 2, 3, 6 and 7
    -- psl suffix1: assert always {r; a[*1 to 2]} |-> b = '1' and a = '0' report "suffix1";

end architecture;
