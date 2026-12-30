library ieee;
use ieee.std_logic_1164.all;

entity sub is
    port ( i : in std_logic;
           o : buffer real;
           b : inout bit;
           l : linkage integer );
end entity;

architecture a of sub is
begin
    o <= 1.5 when i = '1' else 2.5;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;

entity a is
    generic ( gr : real := 2.5; gs : string := "abc"; gt : time := 5 ns );
end entity;

architecture t of a is
    type rec is record
        x : integer;
        y : std_logic_vector(3 downto 0);
        r : real;
    end record;
    type mat is array (0 to 1, 0 to 2) of integer;
    type rv is array (natural range <>) of real;
    signal i   : std_logic := '0';
    signal r   : real := 0.0;
    signal b   : bit;
    signal l   : integer;
    signal rc  : rec := (1, x"a", 0.5);
    signal m   : mat := (others => (others => 7));
    signal big : std_logic_vector(0 to 99) := (others => 'Z');
    signal rr  : rv(0 to 3) := (others => 1.0);
    signal t   : time := 3 ns;
    signal s   : string(1 to 5) := "hello";
    signal c   : character := 'q';
    constant k : integer := 42;
begin
    u : entity work.sub port map (i, r, b, l);

    g : for n in 0 to 1 generate
        signal z : integer := n;
    begin
    end generate;

    p : process is
        variable v : integer := 3;
        variable q : rec;
    begin
        wait for 10 ns;
        i <= not i;
        v := v + 1;
    end process;
end architecture;
