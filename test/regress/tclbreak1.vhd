entity tclbreak1 is
end entity;

architecture test of tclbreak1 is
    signal clk   : bit := '0';
    signal count : natural := 0;
begin

    clk <= not clk after 5 ns;              -- Never ends

    counter: process (clk) is
    begin
        if clk = '1' then
            count <= count + 1;
        end if;
    end process;

    marker: process is
    begin
        wait for 1 us;
        report "running";
        wait;
    end process;

end architecture;
