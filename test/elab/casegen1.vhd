-- The value of a case generate statement must be covered by a choice
entity casegen1 is
    generic ( n : integer := 4; k : integer := 2 );
end entity;

architecture test of casegen1 is
    signal s : integer;
begin
    g: case n generate
        when k     => s <= 1;
        when k + 1 => s <= 2;
    end generate;
end architecture;
