entity sem3 is
end entity;

architecture test of sem3 is
    signal clk, clk2, a, b : bit;

    -- psl default clock is clk'event and clk = '1';

    -- psl sequence s1 is {a; b};               -- OK
    -- psl sequence s2 is {a; s2};              -- Error
    -- psl sequence s3(const n) is a[*n];       -- OK
    -- psl property p1 is always (a -> next b); -- OK
    -- psl property p2 is a -> next p2;         -- Error
    -- psl property p3 is (never a) @(clk2'event and clk2 = '1');  -- OK
    -- psl property p4 is always 5;             -- Error
begin

    -- psl assert p1;                           -- OK
    -- psl assert p3;                           -- OK
    -- psl cover {s1; b};                       -- OK
    -- psl assert always s1 |-> b;              -- OK
    -- psl assert never s1;                     -- OK
    -- psl assert never {a}[*2];                -- OK
    -- psl cover s3(5);                         -- Error
    -- psl cover s3;                            -- Error
    -- psl assert a -> p3;                      -- Error
    -- psl assert a -> p1;                      -- Error
    -- psl assert a -> always b;                -- Error
    -- psl assert {a} |=> never b;              -- Error
    -- psl assert next (always b);              -- Error
    -- psl assert next_event(a) (always b);     -- Error
    -- psl assert (always b) abort a;           -- OK
    -- psl assert next_event(a)[2] (b);         -- OK
    -- psl assert next_event(a)[0] (b);         -- Error
    -- psl assert always next_a[1 to 2] (a -> next b);  -- Error
    -- psl fairness a;                          -- Error
    -- psl cover {a} [[b <= '1';]];             -- Error
    -- psl assert always ended({a; b}) -> b;    -- Error

end architecture;
