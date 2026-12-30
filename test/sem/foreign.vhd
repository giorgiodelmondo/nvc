entity foreign_e is
end entity;

architecture test of foreign_e is
    attribute foreign of test : architecture is "something";  -- Error
begin
end architecture;
