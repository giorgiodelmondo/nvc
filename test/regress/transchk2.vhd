entity transchk2_sub is
    port ( i : in bit_vector;
           o : out bit_vector );
end entity;

architecture test of transchk2_sub is
begin
    o <= i;                      -- Error
end architecture;

-------------------------------------------------------------------------------

entity transchk2 is
end entity;

architecture test of transchk2 is
    signal x2 : bit_vector(1 downto 0) := "10";
    signal y2 : bit_vector(0 to 1);
    signal y8 : bit_vector(7 downto 0);
begin

    u1: entity work.transchk2_sub port map (x2, y2);

    u2: entity work.transchk2_sub port map (x2, y8);

    main: process is
    begin
        wait for 1 ns;
        report "should not reach here";
        wait;
    end process;

end architecture;
