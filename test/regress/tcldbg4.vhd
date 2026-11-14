entity tcldbg4 is
end entity;

architecture test of tcldbg4 is
    signal clk   : bit := '0';
    signal count : natural := 0;
begin

    clk <= not clk after 5 ns when now < 1 us;

    counter: process (clk) is
    begin
        if clk = '1' then
            count <= count + 1;
        end if;
    end process;

end architecture;
