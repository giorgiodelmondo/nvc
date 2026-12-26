library ieee;
use ieee.std_logic_1164.all;

package tclpath1_pkg is
    type t_col is (red, green, blue);
    type t_rec is record
        x : std_logic;
        v : std_logic_vector(3 downto 0);
    end record;
    type t_array is array (natural range <>) of t_rec;
    type t_nested is record
        a : t_array(1 downto 0);
        n : integer;
    end record;
    type t_nested_array is array (integer range <>) of t_nested;
    type t_2d is array (natural range <>, natural range <>) of t_rec;
    type t_enum is array (t_col) of t_rec;
    type t_twice is array (natural range <>) of t_array(0 to 1);
    type t_open is record
        s : std_logic_vector;
        r : t_array;
    end record;
    type t_open_array is array (natural range <>) of t_open;
end package;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;
use work.tclpath1_pkg.all;

entity sub is
    generic ( N : natural );
    port ( i : in std_logic;
           o : out t_array;
           p : out t_nested );
end entity;

architecture test of sub is
    signal loc : t_array(N + 1 downto N);
begin
    o(o'left).x <= i;
    o(o'right).v <= X"6";
    p.a(1).x <= not i;
    p.a(0).x <= 'Z';
    p.n <= N;
    loc(N).x <= i;
    loc(N + 1).x <= not i;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;
use work.tclpath1_pkg.all;

entity tclpath1 is
end entity;

architecture test of tclpath1 is
    signal ra : t_array(0 to 1);        -- 61
    signal na : t_nested_array(-1 to 0);
    signal m  : t_2d(0 to 1, 2 downto 1);
    signal e  : t_enum;
    signal aa : t_twice(4 to 5);
    signal u  : t_open_array(3 downto 2)(s(1 to 3), r(5 to 6));
    signal c  : integer := 0;
begin
    ra <= ( ('0', X"1"), ('1', X"2") );
    na(-1).a(1).x <= '1';
    na(0).a(0).v  <= X"9";
    na(0).n       <= 42;
    m(0, 2).x     <= '0';
    m(1, 1).v     <= X"c";
    e(green).x    <= '1';
    aa(4)(1).x    <= '0';
    aa(5)(0).x    <= '1';
    u(3).s        <= "010";
    u(2).r(6).v   <= X"3";

    g: for k in 0 to 1 generate
        signal gr : t_array(7 to 8);
        signal no : t_nested;
    begin
        s: entity work.sub
            generic map ( k + 2 )
            port map ( '1', gr, no );
    end generate;

    b: block is
        signal o1 : t_array(11 to 12);
        signal o2 : t_nested;
    begin
        s: entity work.sub generic map ( 0 ) port map ( '0', o1, o2 );
    end block;

    p: process (ra) is
        variable v : t_array(1 to 2);
    begin
        v(2) := ra(1);
        c <= c + 1;
    end process;
end architecture;
