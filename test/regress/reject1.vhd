-- Pulse rejection must only compare the elements that belong to the driver
-- of each part of a signal, 1076-2008 section 10.5.2.2

entity reject1_sub is
    port ( i : in bit_vector(1 downto 0);
           o : out bit_vector(1 downto 0) );
end entity;

architecture test of reject1_sub is
begin
    o <= i;
end architecture;

-------------------------------------------------------------------------------

entity reject1 is
end entity;

architecture test of reject1 is
    signal v, z : bit_vector(3 downto 0) := X"0";
    signal p, q : bit_vector(1 downto 0);
begin

    z <= v after 4 ns;

    -- The ports divide the signal into two parts
    u1: entity work.reject1_sub port map (z(3 downto 2), p);
    u2: entity work.reject1_sub port map (z(1 downto 0), q);

    process is
    begin
        wait for 10 ns;
        v <= "0100";
        wait for 1 ns;
        v <= "0101";
        wait for 3 ns;
        wait for 1 ps;
        assert z = "0100";              -- Not changed again
        assert p = "01";
        assert q = "00";
        wait for 1 ns;
        assert z = "0101";
        assert q = "01";
        wait;
    end process;

end architecture;
