-- Configuration specifications ending with END FOR
entity config9_sub is
    port ( x : in integer; y : out integer );
end entity;
architecture a1 of config9_sub is
begin
    y <= x + 1;
end architecture;
architecture a2 of config9_sub is
begin
    y <= x + 2;
end architecture;

entity config9 is
end entity;
architecture test of config9 is
    component comp is
        port ( x : in integer; y : out integer );
    end component;

    for u1 : comp use entity work.config9_sub(a1);
    end for;
    for others : comp use entity work.config9_sub(a2);
    end for;

    signal a, b, c : integer := 0;
begin

    u1: comp port map ( a, b );
    u2: comp port map ( a, c );

    tst: process
    begin
        a <= 5;
        wait for 1 ns;
        assert b = 6 severity failure;
        assert c = 7 severity failure;
        wait;
    end process;

end architecture;
