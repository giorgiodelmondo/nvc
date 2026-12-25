library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity tclwhen1 is
end entity;

architecture test of tclwhen1 is
    type t_state is (IDLE, BUSY, DONE);
    type t_mem is array (0 to 3) of std_logic_vector(7 downto 0);

    constant LIMIT : integer := 3;

    signal clk   : std_logic := '0';
    signal en    : std_logic := '1';
    signal count : unsigned(7 downto 0) := (others => '0');
    signal diff  : signed(3 downto 0) := "0010";
    signal state : t_state := IDLE;
    signal mem   : t_mem := (others => X"00");
    signal glitch : bit;
    signal dly   : std_logic := '0';
    signal level : real := 0.0;
    signal hold  : time := 5 ns;
    signal txt   : string(1 to 2) := "ab";
    signal ok    : boolean;
    signal seen  : integer := 0;
begin

    clk <= not clk after 5 ns when now < 200 ns;

    process (clk) is
        variable n : integer := 0;
    begin
        if rising_edge(clk) and en = '1' then
            n := n + 1;
            count <= count + 1;
            diff <= diff - 1;
            mem(n mod 4) <= std_logic_vector(count);
            level <= level + 0.5;
            ok <= n > 5;
            if n mod 4 = 0 then
                state <= DONE;
            else
                state <= BUSY;
            end if;
        end if;
    end process;

    -- One delta cycle long
    dly <= clk;
    glitch <= '1' when clk = '1' and dly = '0' else '0';

    process (en) is
    begin
        seen <= seen + 1;
    end process;

end architecture;
