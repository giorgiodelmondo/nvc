-- A block of a generate statement that is configured twice
entity config4_leaf is
end entity;

architecture test of config4_leaf is
begin
end architecture;

entity config4_top is
end entity;

architecture test of config4_top is
    component config4_leaf is
    end component;
begin
    g: for i in 0 to 3 generate
        u: config4_leaf;
    end generate;
end architecture;

configuration config4 of config4_top is
    for test
        for g(0 to 2)
            for u : config4_leaf use entity work.config4_leaf(test); end for;
        end for;
        for g(2)                        -- Error
            for u : config4_leaf use entity work.config4_leaf(test); end for;
        end for;
    end for;
end configuration;
