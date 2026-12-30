entity psl31 is
end entity;

architecture test of psl31 is
    signal clk, clk2  : bit;
    signal r, a, b, z : bit;

    -- Cycle                       0123456789
    constant seq_r : bit_vector := "0100001000";
    constant seq_a : bit_vector := "0101001010";
    constant seq_b : bit_vector := "0011001101";

    -- psl default clock is clk'event and clk = '1';

    -- psl sequence s_rb is {r; b};
    -- psl property p_next is always (r -> next b);
    -- psl property p_bare is r -> next b;
    -- psl property p_both is (p_bare and (a -> next (a = '0')));
    -- psl property p_impl is always s_rb |=> a;
    -- psl property p_never is never {s_rb; a; a};
    -- psl property p_clock is (always (r -> next b)) @(clk2'event and clk2 = '1');
    -- psl property p_abort is (always (r -> next z)) async_abort b;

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

    -- psl one: assert p_next;
    -- psl two: assert always p_bare;
    -- psl three: assert always (p_bare);
    -- psl four: assert always p_both;
    -- psl five: assert p_impl;
    -- psl six: assert p_never;
    -- psl seven: assert p_clock;
    -- psl eight: assert p_abort;
    -- psl nine: assert always s_rb |-> (r = '0' or p_bare);
    -- psl ten: assert always (r -> s_rb);

end architecture;
