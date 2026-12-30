-- 'VALUE of composite types with VHDL-2019
entity value5_sub is
    generic ( n : positive );
end entity;

architecture test of value5_sub is
    constant m : integer := n * 2;

    type t_word_array is array (1 to 3) of bit_vector(m downto 1);
    type t_int_array is array (1 to m) of integer;

    type t_rec is record
        a : bit_vector(1 to m);
        b : t_int_array;
        c : natural;
        d : character;
    end record;

    type t_rec_array is array (1 to 2) of t_rec;
begin

    process is
        variable w : t_word_array;
        variable i : t_int_array;
        variable r : t_rec;
        variable x : t_rec_array;
    begin
        w := (others => (1 => '1', others => '0'));
        w := t_word_array'value(t_word_array'image(w));
        assert w(1)(1) = '1' and w(3)(1) = '1' and w(2)(m) = '0';
        assert t_word_array'value(t_word_array'image(w)) = w;

        for k in i'range loop
            i(k) := k * n;
        end loop;
        assert t_int_array'value(t_int_array'image(i)) = i;

        r := (a => (others => '0'), b => i, c => n, d => ',');
        r.a(m) := '1';
        assert t_rec'value(t_rec'image(r)) = r;
        r := t_rec'value(t_rec'image(r));
        assert r.a(m) = '1' and r.b(m) = m * n and r.c = n;
        assert r.a'length = m and r.b'length = m;

        x := (others => r);
        x(2).a(1) := '1';
        x := t_rec_array'value(t_rec_array'image(x));
        assert x(1) = r;
        assert x(2).a(1) = '1' and x(2).b(m) = m * n;
        report "done";
        wait;
    end process;

end architecture;

-------------------------------------------------------------------------------

entity value5 is
end entity;

architecture test of value5 is
    type t_fixed is record
        b : bit_vector(1 to 2);
        c : integer;
    end record;
    type t_str is record
        d : character;
        e : string(1 to 3);
        f : integer;
    end record;
    type t_open is record
        b : bit_vector;
        c : integer;
    end record;
begin

    u1: entity work.value5_sub generic map ( 2 );
    u2: entity work.value5_sub generic map ( 5 );

    process is
        variable f : t_fixed;
        variable o : t_open(b(1 to 3));
        variable s : t_str;
    begin
        f := t_fixed'value("(""01"", 5)");
        assert f = ("01", 5);
        o := t_open'value("(""011"", 6)");
        assert o = ("011", 6);
        s := t_str'value("(',',""a,("",7)");
        assert s = (',', "a,(", 7);
        wait;
    end process;

end architecture;
