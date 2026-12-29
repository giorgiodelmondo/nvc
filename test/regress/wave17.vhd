-- Ports connected to a part of a signal have their own values in the waveform
library ieee; use ieee.std_logic_1164.all;
package wave17_pkg is
    type word_array is array (natural range <>) of std_logic_vector(3 downto 0);
    type int_array is array (natural range <>) of integer;
    type real_array is array (natural range <>) of real;
    type time_array is array (natural range <>) of time;
end package;

library ieee; use ieee.std_logic_1164.all; use work.wave17_pkg.all;
entity wave17_leaf is
    port ( n : in std_logic_vector(1 downto 0); m : in std_logic );
end entity;
architecture test of wave17_leaf is begin end architecture;

library ieee; use ieee.std_logic_1164.all; use work.wave17_pkg.all;
entity wave17_sub is
    port ( p  : in std_logic_vector(3 downto 0);
           b  : in std_logic;
           u  : in std_logic_vector;
           w  : in std_logic_vector(3 downto 0);
           wa : in word_array(0 to 1);
           i  : in integer;
           ia : in int_array(1 to 2);
           r  : in real;
           t  : in time;
           f  : in std_logic_vector(7 downto 0);
           o  : out std_logic_vector(3 downto 0) );
end entity;
architecture test of wave17_sub is
begin
    o <= not p;
    l : entity work.wave17_leaf port map ( p(2 downto 1), p(3) );
end architecture;

library ieee; use ieee.std_logic_1164.all; use work.wave17_pkg.all;
entity wave17 is end entity;
architecture test of wave17 is
    signal v, y : std_logic_vector(7 downto 0) := X"00";
    signal m    : word_array(0 to 2) := (others => X"0");
    signal n    : int_array(0 to 3) := (others => 0);
    signal q    : real_array(0 to 1) := (others => 0.0);
    signal d    : time_array(0 to 1) := (others => 0 ns);
begin
    s : entity work.wave17_sub
        port map ( p => v(5 downto 2), b => v(1), u => v(7 downto 5), w => m(2),
                   wa => m(1 to 2), i => n(3), ia => n(1 to 2), r => q(1),
                   t => d(1), f => v, o => y(7 downto 4) );
    v <= X"a5" after 1 ns, X"a4" after 2 ns, X"24" after 3 ns;
    m <= (X"1", X"2", X"3") after 1 ns;
    n <= (10, 11, 12, 13) after 1 ns;
    q <= (1.5, 2.5) after 1 ns;
    d <= (1 ns, 5 ns) after 1 ns;
end architecture;
