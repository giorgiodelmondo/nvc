-- Type conversion to a constrained subtype as the actual of an
-- unconstrained port
entity conv22_sub is
    generic ( l, r : integer );
    port ( i : in bit_vector );
end entity;

architecture test of conv22_sub is
begin
    process is
    begin
        assert i'left = l report integer'image(i'left);
        assert i'right = r report integer'image(i'right);
        wait for 2 ns;
        assert i = X"a5";
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity conv22 is
end entity;

architecture test of conv22 is
    subtype t8 is bit_vector(7 downto 0);
    subtype u8 is bit_vector(1 to 8);
    signal x : t8;
begin
    u1 : entity work.conv22_sub
        generic map (7, 0) port map (i => t8(x));
    u2 : entity work.conv22_sub
        generic map (1, 8) port map (i => u8(x));

    x <= X"a5" after 1 ns;
end architecture;
