-- The ranges of the ports are larger than those of the signals: a value
-- outside the range is an error but not the initial value of the port

entity portrng1_sub is
    generic ( max : integer );
    port ( clk : in bit;
           i   : in integer range 0 to max;
           o   : out integer;
           r   : out real;
           io  : inout integer := 5 );
end entity;

architecture test of portrng1_sub is
begin
    process (clk) is
    begin
        if clk'event then
            o <= i - 2;
            r <= real(i) / 2.0;
            io <= io + 1;
        end if;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity portrng1 is
end entity;

architecture test of portrng1 is
    type int_array is array (natural range <>) of integer;
    subtype small is real range 0.0 to 10.0;
    signal clk  : bit;
    signal a    : int_array(0 to 2) := (7, 8, 9);
    signal n, m : natural;
    signal f    : small;
begin

    u : entity work.portrng1_sub
        generic map ( 9 )
        port map ( clk, a(1), r => f, io => m, o => n );

    process is
    begin
        wait for 1 ns;
        assert n = integer'low;  -- Not assigned yet
        wait for 1 ns;
        clk <= '1';
        wait for 1 ns;
        assert n = 6;
        assert f = 4.0;
        assert m = 6;
        a(1) <= 9;
        clk <= '0';
        wait for 1 ns;
        assert n = 6 or n = 7;
        report "still running";
        a(1) <= 1;
        wait for 1 ns;
        clk <= '1';
        wait for 1 ns;
        report "must not be reached" severity failure;
        wait;
    end process;

end architecture;
