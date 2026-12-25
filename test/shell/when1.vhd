entity when1 is
end entity;

architecture test of when1 is
    signal clk : bit;
    signal n   : integer := 0;
begin

    clk <= not clk after 5 ns;

    p1: process (clk) is
        variable v : integer := 0;
    begin
        v := v + 1;
        n <= n + 2;
    end process;

end architecture;
