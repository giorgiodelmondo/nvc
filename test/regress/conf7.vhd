-- Test index specifications in block configurations
entity conf7_leaf is
    generic ( g : integer := 0 );
    port ( y : out integer );
end entity;

architecture one of conf7_leaf is
begin
    y <= 100 + g;
end architecture;

architecture two of conf7_leaf is
begin
    y <= 200 + g;
end architecture;

architecture three of conf7_leaf is
begin
    y <= 300 + g;
end architecture;

-------------------------------------------------------------------------------

entity conf7_top is
    generic ( n : integer := 6 );
end entity;

architecture test of conf7_top is
    component conf7_leaf is
        port ( y : out integer );
    end component;

    type colour is (red, green, blue);
    subtype warm is colour range red to green;
    type int_vector is array (natural range <>) of integer;
    type int_vector_2d is array (natural range <>, natural range <>) of integer;
    type colour_vector is array (colour) of integer;

    signal r : int_vector(1 to n);
    signal c, w : colour_vector;
    signal m : int_vector_2d(0 to 1, 0 to 1);
begin

    g1: for i in 1 to n generate
        u: conf7_leaf port map ( r(i) );
    end generate;

    g2: for i in colour generate
        u: conf7_leaf port map ( c(i) );
    end generate;

    g3: for i in 0 to 1 generate
        g4: for j in 0 to 1 generate
            u: conf7_leaf port map ( m(i, j) );
        end generate;
    end generate;

    g5: for i in colour generate
        u: conf7_leaf port map ( w(i) );
    end generate;

    process is
    begin
        wait for 1 ns;
        assert r = (101, 202, 202, 303, 303, 303);
        assert c = (100, 200, 300);
        assert m = ((100, 200), (300, 300));
        assert w = (111, 111, 222);
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

configuration conf7 of conf7_top is
    for test
        for g1(1)
            for u : conf7_leaf
                use entity work.conf7_leaf(one) generic map ( 1 );
            end for;
        end for;
        for g1(2 to 3)
            for u : conf7_leaf
                use entity work.conf7_leaf(two) generic map ( 2 );
            end for;
        end for;
        for g1(6 downto 4)
            for u : conf7_leaf
                use entity work.conf7_leaf(three) generic map ( 3 );
            end for;
        end for;
        for g2(blue)
            for u : conf7_leaf use entity work.conf7_leaf(three); end for;
        end for;
        for g2(red)
            for u : conf7_leaf use entity work.conf7_leaf(one); end for;
        end for;
        for g2(green)
            for u : conf7_leaf use entity work.conf7_leaf(two); end for;
        end for;
        for g3(0)
            for g4(0)
                for u : conf7_leaf use entity work.conf7_leaf(one); end for;
            end for;
            for g4(1)
                for u : conf7_leaf use entity work.conf7_leaf(two); end for;
            end for;
        end for;
        for g3(1)
            for g4
                for u : conf7_leaf use entity work.conf7_leaf(three); end for;
            end for;
        end for;
        for g5(warm)
            for u : conf7_leaf
                use entity work.conf7_leaf(one) generic map ( 11 );
            end for;
        end for;
        for g5(blue)
            for u : conf7_leaf
                use entity work.conf7_leaf(two) generic map ( 22 );
            end for;
        end for;
    end for;
end configuration;
