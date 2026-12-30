-- Ranges as choices of a case generate statement
entity casegen1_sub is
    generic ( n : integer; c : character );
    port ( o : out integer; p : out integer );
end entity;

architecture test of casegen1_sub is
    subtype sub is integer range 10 to 19;
begin
    g: case n generate
        when 1 to 3 | 5 => o <= 1;
        when 9 downto 7 => o <= 2;
        when sub        => o <= 3;
        when 6 to 4     => o <= 4;      -- Null range
        when others     => o <= 5;
    end generate;

    h: case c generate
        when 'a' to 'f' => p <= 1;
        when others     => p <= 2;
    end generate;
end architecture;

entity casegen1 is
end entity;

architecture test of casegen1 is
    type int_vector is array (natural range <>) of integer;
    signal o, p : int_vector(0 to 20);
begin
    g: for i in 0 to 20 generate
        u: entity work.casegen1_sub
            generic map ( i, character'val(character'pos('Z') + i) )
            port map ( o(i), p(i) );
    end generate;

    process is
    begin
        wait for 1 ns;
        for i in 0 to 20 loop
            case i is
                when 1 to 3 | 5 => assert o(i) = 1;
                when 7 to 9     => assert o(i) = 2;
                when 10 to 19   => assert o(i) = 3;
                when others     => assert o(i) = 5;
            end case;
            if i >= 7 and i <= 12 then
                assert p(i) = 1;
            else
                assert p(i) = 2;
            end if;
        end loop;
        wait;
    end process;
end architecture;
