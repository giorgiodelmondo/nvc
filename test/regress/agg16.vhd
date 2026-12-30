-- Choices given by name in the target of an assignment and in the
-- association of a parameter
entity agg16 is
end entity;

architecture test of agg16 is
    type rec is record
        x, y : integer;
    end record;
    type down_t is array (3 downto 1) of bit;
    type mat_t is array (1 to 2, 1 to 2) of bit;

    type cube_t is array (1 to 2, 1 to 2, 1 to 2) of integer;
    type arr_t is array (1 to 2) of bit_vector(1 to 2);
    type item is record
        x : integer;
        y : bit_vector(1 to 2);
    end record;
    type items is array (natural range <>) of item;
    type open_rec is record
        x : integer;
        y : bit_vector;
    end record;

    procedure set (variable v : out bit_vector(1 to 3)) is
    begin
        v := "100";
    end procedure;

    procedure set (variable v : out rec) is
    begin
        v := (3, 4);
    end procedure;

    procedure check (v : in bit_vector(1 to 3); expect : in bit_vector) is
    begin
        assert v = expect report to_string(v) severity failure;
    end procedure;

    procedure check_open (v : in bit_vector; expect : in bit_vector;
                          left : in integer) is
    begin
        assert v = expect report to_string(v) severity failure;
        assert v'left = left severity failure;
    end procedure;

    signal s1, s2 : integer;
    signal b1, b2, b3 : bit;
    signal m1, m2, m3, m4 : bit;
    signal i1, i2 : integer;
    signal y1, y2 : bit;
    signal y3 : bit_vector(1 to 2);
begin
    ((m1, m2), (m3, m4)) <= mat_t'("10", "01");
    ((i1, (y1, y2)), (i2, y3)) <= items'((1, "10"), (2, "01"));
    (y => s1, x => s2) <= rec'(1, 2);
    (2 => b1, 1 => b2, 3 => b3) <= bit_vector'("100");

    process is
        variable a, b, c, d : bit;
        variable v : bit_vector(1 to 2);
        variable m, n, o, p, q, r, s, t : integer;
        variable u : open_rec(y(1 to 2)) := (4, "10");
    begin
        (y => m, x => n) := rec'(1, 2);
        assert m = 2 and n = 1;
        (2 => a, 1 => b, 3 => c) := bit_vector'("100");
        assert a = '0' and b = '1' and c = '0';
        (1 => a, 2 => b, 3 => c) := down_t'("100");
        assert a = '0' and b = '0' and c = '1';
        (2 to 3 => v, 1 => c) := bit_vector'("100");
        assert v = "00" and c = '1';
        (2 => (a, b), 1 => (2 => c, 1 => d)) := mat_t'("10", "01");
        assert a = '0' and b = '1' and c = '0' and d = '1';

        ((a, b), (c, d)) := mat_t'("10", "01");
        assert a = '1' and b = '0' and c = '0' and d = '1';
        (v, (c, d)) := arr_t'("10", "01");
        assert v = "10" and c = '0' and d = '1';
        (((m, n), (o, p)), ((q, r), (s, t))) :=
            cube_t'(((1, 2), (3, 4)), ((5, 6), (7, 8)));
        assert m = 1 and n = 2 and o = 3 and p = 4;
        assert q = 5 and r = 6 and s = 7 and t = 8;
        ((m, (a, b)), (n, v)) := items'((1, "10"), (2, "01"));
        assert m = 1 and n = 2 and a = '1' and b = '0' and v = "01";
        (m, v) := u;
        assert m = 4 and v = "10";
        (n, (a, b)) := u;
        assert n = 4 and a = '1' and b = '0';

        set(v.y => m, v.x => n);
        assert m = 4 and n = 3;
        set(v(3) => a, v(1) => b, v(2) => c);
        assert a = '0' and b = '1' and c = '0';
        set(v(2 to 3) => v, v(1) => a);
        assert v = "00" and a = '1';

        check(v(1 to 2) => "01", v(3) => '1', expect => "011");
        check(v(3) => '1', v(1 to 2) => "01", expect => "011");
        check(v(1 to 3) => "110", expect => "110");
        check(v(2 to 3) => (others => '1'), v(1) => '0', expect => "011");
        check_open(v(1 to 2) => "01", v(3) => '1', expect => "011", left => 1);
        check_open(v(3 downto 2) => "01", v(1) => '1', expect => "011",
                   left => 3);

        wait for 1 ns;
        assert s1 = 2 and s2 = 1;
        assert b1 = '0' and b2 = '1' and b3 = '0';
        assert m1 = '1' and m2 = '0' and m3 = '0' and m4 = '1';
        assert i1 = 1 and y1 = '1' and y2 = '0';
        assert i2 = 2 and y3 = "01";
        wait;
    end process;
end architecture;
