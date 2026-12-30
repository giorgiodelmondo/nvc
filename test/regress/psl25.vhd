entity psl25 is
end entity;

architecture test of psl25 is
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

    -- All of these hold: B is true in cycle 3 after A in cycles 1 and 2 and
    -- both are true in cycle 6

    -- psl until1: assert always (r -> (a until b));
    -- psl until2: assert always (r -> (a until! b));
    -- psl until3: assert always (z or (r -> (a until b)));
    -- psl until4: assert r = '0' until r = '1';
    -- psl until5: assert (a = '0' and z = '1') or (z = '0' until_ a = '1');
    -- psl until6: assert z = '0' until!_ a = '1';

    -- psl before1: assert always (r -> next (b before r));
    -- psl before2: assert always (r -> (a before_ b));
    -- psl before3: assert always (r -> (a before!_ b));
    -- psl before4: assert a before! b;
    -- psl before5: assert always (z = '1' before z = '1');

    -- psl next_e1: assert r -> next_e[1 to 2] (z);
    -- psl next_e2: assert always (r -> next_e[0 to 2] (b));
    -- psl next_e3: assert always (b -> next_e[3 to 6] (a));
    -- psl next_e4: assert next_e![3 to 3] (b);

    -- psl next_a1: assert always (z -> next_a[1 to 2] (z));
    -- psl next_a2: assert always (r -> next_a[4 to 4] (z = '0'));
    -- psl next_a3: assert next_a![1 to 2] (a);
    -- psl next_a4: assert always (b -> next_a[1 to 2] (a = '0'));

    -- psl next1: assert always (r -> next! (r = '0'));

end architecture;
