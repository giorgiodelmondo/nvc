package restart1_pack is
    signal pk : integer := 0;
end package;

-------------------------------------------------------------------------------

entity restart1 is
end entity;

use work.restart1_pack.all;

architecture test of restart1 is
    signal clk : bit := '0';
    signal n   : integer := 0;
    signal v   : bit_vector(7 downto 0) := X"00";
    signal p   : integer := 0;
    signal m   : integer := 0;
begin

    clk <= not clk after 5 ns;

    process (clk) is
        variable count : integer := 0;
    begin
        if clk'event and clk = '1' then
            n <= n + 1;
            v <= v(6 downto 0) & not v(7);
            count := count + 1;
            m <= count;
        end if;
    end process;

    pk <= n * 2;
    p <= pk;

end architecture;
