package partport1_pkg is
    type byte_array is array (natural range <>) of bit_vector(7 downto 0);
    type bv_array is array (natural range <>) of bit_vector;
    type rec is record
        a : bit;
        b : bit_vector(3 downto 0);
    end record;
    type rec_array is array (natural range <>) of rec;
end package;

-------------------------------------------------------------------------------

use work.partport1_pkg.all;

entity partport1_sub is
    port ( v : out byte_array;
           u : out bv_array;
           w : in bit_vector;
           x : out rec_array;
           y : in rec );
end entity;

architecture test of partport1_sub is
begin

    main: process is
    begin
        assert v'left = 1 and v'right = 2 severity failure;
        assert u'length = 4 and u'element'length = 3 severity failure;
        assert w'left = 7 and w'right = 0 severity failure;
        assert x'length = 2 severity failure;
        v(1) <= X"a5";
        v(2) <= X"3c";
        for i in u'range loop
            u(i) <= "011";
        end loop;
        x(0) <= ('1', "0101");
        x(1) <= ('0', "1010");
        wait for 1 ns;
        assert w = X"e7" severity failure;
        assert y = ('1', "0110") severity failure;
        wait;
    end process;

end architecture;

-------------------------------------------------------------------------------

entity partport1 is
end entity;

use work.partport1_pkg.all;

-- The bounds of a port without constraint come from names with more than
-- one index or slice
architecture test of partport1 is
    signal s, t : bit_vector(7 downto 0);
    signal p, q : bv_array(0 to 1)(2 downto 0);
    signal m    : bit_vector(3 downto 0) := "1110";
    signal n    : bit_vector(3 downto 0) := "0111";
    signal k    : bit;
    signal l    : bit_vector(3 downto 0);
    signal o    : rec;
    signal e    : bit := '1';
    signal f    : bit_vector(3 downto 0) := "0110";
begin

    u1: entity work.partport1_sub
        port map (
            v(1)(3 downto 0) => s(3 downto 0),
            v(1)(7 downto 4) => s(7 downto 4),
            v(2)(7 downto 4) => t(7 downto 4),
            v(2)(3 downto 0) => t(3 downto 0),
            u(0 to 1)        => p,
            u(2 to 3)        => q,
            w(7 downto 4)    => m,
            w(3 downto 0)    => n,
            x(0).a           => k,
            x(0).b           => l,
            x(1)             => o,
            y.a              => e,
            y.b              => f );

    main: process is
    begin
        wait for 2 ns;
        assert s = X"a5" severity failure;
        assert t = X"3c" severity failure;
        assert p(0) = "011" and q(1) = "011" severity failure;
        assert k = '1' and l = "0101" severity failure;
        assert o = ('0', "1010") severity failure;
        wait;
    end process;

end architecture;
