entity tcldbg3 is
end entity;

architecture test of tcldbg3 is
    signal count : natural := 0;
begin

    counter: process is
        variable step : natural := 1;
    begin
        wait for 10 ns;

        -- A comment line before the statement
        count <= count + step;
        wait for 10 ns;
        count <= count + step;
        wait;
    end process;

end architecture;
