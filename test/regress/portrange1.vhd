entity portrange1_sub is
    port ( i : in natural;
           o : out integer );
end entity;

architecture test of portrange1_sub is
begin
    o <= i + 1;
end architecture;

-------------------------------------------------------------------------------

entity portrange1 is
end entity;

architecture test of portrange1 is
    signal a : natural := 1;
    signal b : integer;
    signal c : integer := 1;
    signal d : natural;
begin

    u1: entity work.portrange1_sub port map (a, b);

    u2: entity work.portrange1_sub port map (c, d);  -- Two warnings

    main: process is
    begin
        wait for 1 ns;
        assert b = 2 severity failure;
        assert d = 2 severity failure;
        wait;
    end process;

end architecture;
