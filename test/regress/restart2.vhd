entity restart2 is
end entity;

architecture test of restart2 is
    signal x : bit;
    signal r : real := 0.5;
begin

    process is
    begin
        wait for 10 ns;
        x <= '1';
        r <= 1.5;
        wait for 10 ns;
        x <= '0';
        wait;
    end process;

end architecture;
