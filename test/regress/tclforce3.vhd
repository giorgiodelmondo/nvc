entity tclforce3 is
end entity;

architecture test of tclforce3 is
    signal clk   : bit;
    signal quiet : bit;
    signal count : natural;
begin

    process is
    begin
        for i in 1 to 3 loop
            wait until clk = '1';
            count <= i;
        end loop;
        wait;
    end process;

end architecture;
