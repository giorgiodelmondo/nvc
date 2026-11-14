entity tcl7 is
end entity;

architecture test of tcl7 is
    signal x : bit;
begin

    process is
    begin
        wait for 40 ns;
        x <= '1';
        wait for 110 ns;
        x <= '0';
        wait;
    end process;

end architecture;
