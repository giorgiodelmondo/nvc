-- Test process(all) with signals that are read inside subprograms
entity sens2 is
end entity;

architecture test of sens2 is
    type int_vector is array (natural range <>) of integer;
    type rec is record
        x, y : integer;
    end record;

    signal a, b, c, d, e, unused : integer := 0;
    signal v : int_vector(0 to 3) := (others => 0);
    signal r : rec := (0, 0);
    signal s1, s2, s3, s4, s5, s6, s7 : integer := 0;
    signal runs : integer := 0;

    impure function read_a return integer;      -- Body follows below

    impure function read_deep (n : integer) return integer is
        constant k : integer := n mod 4;
        alias w : int_vector(1 to 4) is v;
    begin
        if n > 0 then
            return read_deep(n - 1) + w(k + 1);
        else
            return read_a;
        end if;
    end function;

    impure function read_a return integer is
    begin
        return a;
    end function;

    procedure drive (signal o : out integer; constant i : in integer) is
    begin
        o <= i + r.y;
    end procedure;

    procedure get (signal i : in integer; variable o : out integer) is
    begin
        o := i;
    end procedure;

    function pure_add (x, y : integer) return integer is
    begin
        return x + y;
    end function;

    impure function not_called return integer is
    begin
        return unused;
    end function;
begin
    p1: process (all) is
    begin
        s1 <= read_a;
    end process;

    p2: process (all) is
    begin
        s2 <= read_deep(3);
    end process;

    p3: process (all) is
    begin
        drive(s3, b);
    end process;

    p4: process (all) is
        variable t : integer;
    begin
        get(c, t);
        s4 <= t;
    end process;

    p5: process (all) is
        impure function nested return integer is
        begin
            return pure_add(d, read_a);
        end function;
    begin
        s5 <= nested;
    end process;

    b1: block is
        signal local : integer := 0;

        impure function read_local return integer is
        begin
            return local;
        end function;
    begin
        local <= e;

        g: for i in 1 to 1 generate
            p6: process (all) is
            begin
                s6 <= read_local + i;
            end process;
        end generate;
    end block;

    p7: process (all) is
        variable count : integer := 0;
    begin
        count := count + 1;
        runs <= count;
        s7 <= pure_add(d, 1);
    end process;

    check: process is
    begin
        wait for 1 ns;
        assert s6 = 1;
        assert runs = 1;

        a <= 5;
        wait for 1 ns;
        assert s1 = 5;
        assert s2 = 5;
        assert s5 = 5;

        v(2) <= 7;
        wait for 1 ns;
        assert s2 = 12;

        r.y <= 3;
        wait for 1 ns;
        assert s3 = 3;

        b <= 4;
        wait for 1 ns;
        assert s3 = 7;

        c <= 9;
        wait for 1 ns;
        assert s4 = 9;

        e <= 6;
        wait for 1 ns;
        assert s6 = 7;
        assert runs = 1;

        unused <= 1;
        wait for 1 ns;
        assert runs = 1;

        d <= 2;
        wait for 1 ns;
        assert s5 = 7;
        assert s7 = 3;
        assert runs = 2;

        wait;
    end process;
end architecture;
