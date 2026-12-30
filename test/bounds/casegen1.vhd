entity casegen1 is
    generic ( n : integer := 1; v : bit_vector(1 downto 0) := "00" );
end entity;

architecture test of casegen1 is
    signal y : integer;
    constant k : integer := n + 1;
begin
    g1: case n generate
        when 1 =>
            y <= 1;
        when 1 =>                       -- Error
            y <= 2;
        when others =>
    end generate;

    g2: case n generate                 -- Warning
        when 1 =>
        when 2 =>
    end generate;

    g3: case v generate
        when "00" =>
        when "00" =>                    -- Error
        when others =>
    end generate;

    g4: case n generate                 -- Checked during elaboration
        when k =>
        when 5 =>
    end generate;
end architecture;
