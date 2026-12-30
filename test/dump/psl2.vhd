entity psl2 is
end entity;

architecture test of psl2 is
    signal clk, a, b : boolean;

    -- psl default clock is clk;

    -- psl sequence s1 is {a[+]; b[->2]; a[=1]};
    -- psl property p1 is always s1 |=> eventually! b;
begin

    -- psl assert p1;
    -- psl assert always s1 |-> next_event!(a)[2] (b);
    -- psl assert a -> next_e[1 to 2] (b);

end architecture;
