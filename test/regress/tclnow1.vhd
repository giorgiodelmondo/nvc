entity tclnow1 is
end entity;

architecture test of tclnow1 is
    signal clk, d  : bit;
    signal forced  : bit;
    signal count   : natural;
    signal clk_at  : delay_length;
    signal d_at    : delay_length;
begin

    forced <= '0';

    process (clk) is
    begin
        if clk'event and clk = '1' then
            count <= count + 1;
            clk_at <= now;
        end if;
    end process;

    process is
    begin
        wait on d, forced;
        d_at <= now;
    end process;

    process is
    begin
        wait for 10 ns;
        wait;
    end process;

end architecture;
