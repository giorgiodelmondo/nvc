entity psl32 is
end entity;

architecture test of psl32 is
    signal clk, clk2  : bit;
    signal r, a, b, z : bit;

    -- Cycle                       0123456789
    constant seq_r : bit_vector := "0100001000";
    constant seq_a : bit_vector := "0101001010";
    constant seq_b : bit_vector := "0011001101";

    -- psl default clock is clk'event and clk = '1';

    -- psl sequence s_rb is {r; b};
    -- psl property p_bare is r -> next a;
    -- psl property p_never is never s_rb;
    -- psl property p_clock is (always p_bare) @(clk2'event and clk2 = '1');

begin

    clk2 <= clk after 1 ns;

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

    -- Covered in cycles 2 and 7
    -- psl one: cover s_rb report "one";

    -- Covered in cycle 3
    -- psl two: cover {s_rb; b} report "two";

    -- These fail in cycles 2 and 7
    -- psl three: assert always p_bare report "three";
    -- psl four: assert p_never report "four";
    -- psl five: assert p_clock report "five";
    -- psl six: assert always (r -> ((next b) and p_bare)) report "six";

end architecture;
