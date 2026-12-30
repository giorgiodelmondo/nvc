entity psl33 is
end entity;

architecture test of psl33 is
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

    -- Repetitions that may be empty
    -- psl never1: assert never {r; a[*]; z};
    -- psl never2: assert never {r; a[*0 to 1]; b = '1' and r = '0'; b};
    -- psl never3: assert never {r; b[*0 to 1]; a = '0' and b = '0'};
    -- psl never4: assert never {r; a[*2]; b[*0 to 1]; r = '0' and b = '0'; a = '0'};

    -- Only one of the possible matches has to complete
    -- psl weak1: assert always (r -> {r; a[*]; b});
    -- psl weak2: assert always (r -> {r; a[*0 to 3]; b});
    -- psl weak3: assert always (r -> {r; a[*1 to 2]; b});
    -- psl weak4: assert always {r} |=> {a[+]; b};
    -- psl weak5: assert always {r} |=> {b[->]; b = '0'};
    -- psl weak6: assert always {r} |=> {b[->1]; a[*0 to 1]; b[*0 to 1]; z = '0'};
    -- psl weak7: assert always (r -> {[*2 to 3]; b});

    -- The first operand matches in more than one cycle
    -- psl suffix1: assert always {r; a[*]} |=> {a[*]; b};
    -- psl suffix2: assert always {r; a[*0 to 1]} |-> a = '1' or r = '1';

end architecture;
