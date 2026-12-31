package ename20_pkg is
    type rec is record
        a, b : bit_vector;
    end record;
    procedure drive (signal s : out bit_vector);
    procedure drive (signal s : out integer);
end package;
package body ename20_pkg is
    procedure drive (signal s : out bit_vector) is
        variable v : bit_vector(s'range) := (others => '1');
    begin
        s <= v;
    end procedure;
    procedure drive (signal s : out integer) is
    begin
        s <= 5;
    end procedure;
end package body;

use work.ename20_pkg.all;
entity ename20_sub is
end entity;
architecture test of ename20_sub is
    signal r : rec(a(3 downto 0), b(1 downto 0));
    signal i : integer := 0;
    signal v : bit_vector(1 to 3);
begin
end architecture;

use work.ename20_pkg.all;
entity ename20 is
end entity;
architecture test of ename20 is
begin
    u : entity work.ename20_sub;
    tst: process
    begin
        drive(<<signal .ename20.u.i : integer>>);
        drive(<<signal .ename20.u.v : bit_vector(1 to 3)>>);
        drive(<<signal .ename20.u.r : rec(a(3 downto 0), b(1 downto 0))>>.a);
        wait for 1 ns;
        assert <<signal .ename20.u.i : integer>> = 5 severity failure;
        assert <<signal .ename20.u.v : bit_vector(1 to 3)>> = "111" severity failure;
        assert <<signal .ename20.u.r : rec(a(3 downto 0), b(1 downto 0))>>.a = "1111" severity failure;
        wait;
    end process;
end architecture;
