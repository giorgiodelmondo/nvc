library ieee;
use ieee.std_logic_1164.all;

entity vhpi39_sub is
    generic ( width : natural := 4 );
    port ( i : in std_logic;
           o : out std_logic_vector(1 to width) );
end entity;

architecture test of vhpi39_sub is
begin
    o <= (others => i);
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;

entity vhpi39 is
end entity;

architecture test of vhpi39 is
    type enum_t is (one, two, six);
    type enum_vec is array (natural range <>) of enum_t;
    type rec_t is record
        a : integer;
        b : std_logic_vector(1 to 3);
        c : enum_vec(1 to 2);
    end record;
    type time_vec is array (natural range <>) of time;
    type real_vec is array (natural range <>) of real;
    type int_vec is array (natural range <>) of integer;
    type mat_t is array (1 to 2, 1 to 2) of integer;
    type rec_vec is array (1 to 2) of rec_t;
    type res_t is range 0 to 1000
        units
            ohm;
            kohm = 1000 ohm;
        end units;
    subtype small_t is integer range 1 to 5;
    subtype volt_t is real range 0.0 to 5.0;

    constant c : integer := 5;
    signal s   : std_logic := '0';
    signal v   : std_logic_vector(7 downto 0) := X"5a";
    signal i   : integer := 42;
    signal n   : small_t := 3;
    signal x   : real := 1.5;
    signal u   : volt_t := 2.5;
    signal t   : time := 5 ns;
    signal e   : enum_t := two;
    signal ev  : enum_vec(1 to 4);
    signal tv  : time_vec(1 to 2);
    signal rv  : real_vec(1 to 3);
    signal iv  : int_vec(1 to 3);
    signal st  : string(1 to 5) := "hello";
    signal ch  : character := 'x';
    signal r   : rec_t;
    signal ra  : rec_vec;
    signal m   : mat_t;
    signal z   : res_t := 500 ohm;
    signal o1  : std_logic_vector(1 to 4);
begin

    sub_i: entity work.vhpi39_sub
        port map ( s, o1 );

    b1: block is
        signal bs : bit;
    begin
        bs <= '1' after 1 ns;
    end block;

    g1: for k in 1 to 2 generate
        signal gs : integer := k;
    begin
        gs <= k + 1 after 1 ns;
    end generate;

    g2: if c = 5 generate
        signal is2 : bit;
    begin
        is2 <= '1' after 1 ns;
    end generate;

    p1: process is
    begin
        wait for 2 ns;
        assert s = '0';
        assert v = X"5a";
        assert i = 42;
        wait;
    end process;

end architecture;
