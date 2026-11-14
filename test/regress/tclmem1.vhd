library ieee;
use ieee.std_logic_1164.all;

entity tclmem1 is
end entity;

architecture test of tclmem1 is
    type mem_t is array (0 to 7) of std_logic_vector(7 downto 0);
    type imem_t is array (10 downto 7) of integer range 0 to 1000;

    signal mem  : mem_t := (others => X"00");
    signal imem : imem_t := (others => 0);
    signal bits : std_logic_vector(3 downto 0) := "0000";
begin

    -- Writes one element at a time with a variable index, then the
    -- whole array
    writer: process is
        variable addr : integer := 3;
    begin
        wait for 10 ns;
        mem(addr) <= X"33";
        addr := 4;
        wait for 10 ns;
        mem(addr) <= X"44";
        wait for 10 ns;
        mem <= (others => X"FF");
        wait for 100 ns;
        mem(0) <= X"01";                -- Breakpoint here
        wait;
    end process;

end architecture;
