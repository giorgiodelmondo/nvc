entity config3_ent is
end entity;

architecture test of config3_ent is
    component comp is
    end component;
begin
    b: block is
    begin
        u: comp;
    end block;

    g: for i in 1 to 3 generate
        u: comp;
    end generate;
end architecture;

configuration config3 of config3_ent is
    for test
        for b(1)                        -- Error
        end for;
        for g(1)                        -- OK
        end for;
        for g(2 to 3)                   -- OK
        end for;
    end for;
end configuration;
