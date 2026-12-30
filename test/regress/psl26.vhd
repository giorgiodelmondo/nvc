entity psl26 is
end entity;

architecture test of psl26 is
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
            wait for 5 ns;              -- Cycle N is at N * 10 + 5 ns
            clk <= '1';
            wait for 5 ns;
            clk <= '0';
        end loop;
        wait;
    end process;

    -- psl default clock is clk'event and clk = '1';

    -- Fails in cycle 3 as A must also hold with B
    -- psl until2: assert always (r -> (a until_ b)) report "until2";

    -- Fails in cycle 6 as A must come strictly first
    -- psl before1: assert always (r -> (a before b)) report "before1";

    -- Fail in cycle 3, before2 also in cycle 6
    -- psl before2: assert always (r -> (z before b)) report "before2";
    -- psl before3: assert always (r -> next[2] (a before_ b)) report "before3";

    -- Fails in cycle 8: B is true in cycle 6 only
    -- psl next_e1: assert always (r -> next_e[1 to 2] (b)) report "next_e1";

    -- Fails in cycles 3 and 7
    -- psl next_a1: assert always (r -> next_a[1 to 2] (a)) report "next_a1";

    -- Fail at the end of the simulation
    -- psl until3: assert next[7] (z = '0' until! b) report "until3";
    -- psl until4: assert next[7] (z = '0' until!_ b) report "until4";
    -- psl before4: assert next[7] (z before! b) report "before4";
    -- psl before5: assert next[7] (z before!_ b) report "before5";
    -- psl next1: assert always (a -> next! (z = '0')) report "next1";
    -- psl next2: assert next[7] (next![3] (z)) report "next2";
    -- psl next_e2: assert next[7] (next_e![0 to 3] (b)) report "next_e2";
    -- psl next_a2: assert next[7] (next_a![0 to 3] (z = '0')) report "next_a2";

end architecture;
