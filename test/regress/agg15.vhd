-- An others choice for record elements with different bounds
entity agg15 is
end entity;

architecture test of agg15 is
    type inner_t is record
        i : bit_vector(7 downto 0);
    end record;

    type mem_t is array (natural range <>) of bit_vector(3 downto 0);

    type r_t is record
        a     : bit_vector(7 downto 0);
        x     : bit;
        b     : bit_vector(10 downto 0);
        inner : inner_t;
        c     : bit_vector(1 to 64);
    end record;

    type two_t is record
        m : mem_t(0 to 2);
        n : mem_t(5 downto 4);
        k : integer;
    end record;

    type unc_t is record
        a, b : bit_vector;
    end record;

    constant c_r : r_t := ( x      => '1',
                            inner  => (i => X"5a"),
                            others => (others => '1') );
    signal s : bit := '1';
    signal t : r_t;
    signal u : unc_t(a(2 downto 0), b(1 to 5));
begin
    process is
        variable v : two_t;
    begin
        assert c_r.a = X"ff";
        assert c_r.x = '1';
        assert c_r.b = "11111111111";
        assert c_r.inner.i = X"5a";
        assert c_r.c = X"ffffffffffffffff";

        t <= ( x => '0', inner => (others => X"33"),
               others => (1 => '0', others => s) );
        u <= (others => (others => s));
        v := ( k => 4, others => (others => (3 => '0', others => s)) );
        wait for 1 ns;
        assert t.a = X"fd";
        assert t.b = "11111111101";
        assert t.c(1) = '0' and t.c(2 to 64) = (2 to 64 => '1');
        assert t.inner.i = X"33";
        assert u.a = "111";
        assert u.b = "11111";
        assert v.m = (0 to 2 => X"7");
        assert v.n = (4 to 5 => X"7");
        assert v.k = 4;
        wait;
    end process;
end architecture;
