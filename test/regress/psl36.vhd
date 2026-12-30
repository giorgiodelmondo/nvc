entity psl36 is
end entity;

architecture test of psl36 is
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

    -- Covered in cycles 2 and 6
    -- psl cover1: cover {{r; a} | {r; z}} report "cover1";

    -- Covered in cycles 3 and 7
    -- psl cover2: cover {{r; a[*2]} & {r; a}} report "cover2";

    -- Covered in cycles 4 and 8
    -- psl cover3: cover {{a; a} within {r; [*2]; b}} report "cover3";

    -- Fails in cycle 6
    -- psl or1: assert always (r -> {{r; b = '0'} | {r; z}}) report "or1";

    -- Fails in cycles 2 and 6
    -- psl and1: assert always (r -> {{r; a} & {r; a = '0'}}) report "and1";

    -- Fails in cycle 4
    -- psl within1: assert always (r -> {{b; a} within {r; [*3]}}) report "within1";

end architecture;
