entity psl35 is
end entity;

architecture test of psl35 is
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

    -- psl or1: assert always (r -> {{r; b} | {r; a}});
    -- psl or2: assert always (r -> {{r; z} | {a = '0'; a; a; b} | {z}});
    -- psl or3: assert never {{r; z} | {a; a; a}};
    -- psl or4: assert always {{r} | {r; a}} |=> {a};

    -- psl and1: assert always (r -> {{r; a[+]; b} & {r; a}});
    -- psl and2: assert always (r -> {{[*3]} & {r; a}});
    -- psl and3: assert never {{r; a; a; b; b} & {r}};

    -- psl within1: assert always (r -> {{a[*2]} within {r; b[->2]}});
    -- psl within2: assert never {{a; a} within {[*2]; r}};
    -- psl within3: assert always {{b; a} within {r; [*3]}} |-> r = '0';

end architecture;
